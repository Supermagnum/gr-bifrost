// SPDX-License-Identifier: GPL-3.0-or-later
#include <boost/ut.hpp>

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Sequence.hpp>
#include <gnuradio-4.0/Tensor.hpp>

#include <gnuradio-4.0/bifrost/BifrostTxHier.hpp>
#include <gnuradio-4.0/bifrost/detail/BifrostFrameFormat.hpp>
#include <gnuradio-4.0/bifrost/detail/LdpcSuperframe.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using namespace boost::ut;
using namespace gnuradio4::bifrost;
namespace bifrost_detail = gnuradio4::bifrost::detail;

namespace {

constexpr int kFss = bifrost_detail::kOpusFrameSamples;

std::vector<float> tone(std::size_t n)
{
    std::vector<float> audio(n);
    for (std::size_t i = 0UZ; i < n; ++i) {
        audio[i] = 0.25F * std::sin(2.0F * 3.14159265F * 440.0F * static_cast<float>(i) / 48000.0F);
    }
    return audio;
}

void sendPtt(BifrostTxHier& tx, bool keyed)
{
    gr::property_map body;
    body[gr::convert_string_domain(std::string_view("ptt"))] = gr::pmt::Value(keyed);
    gr::Message msg;
    msg.cmd  = gr::message::Command::Notify;
    msg.data = std::move(body);
    tx.processMessages(tx.ptt_in, std::move(msg));
}

std::vector<std::vector<std::uint8_t>> drainPdus(gr::MsgPortIn& sink)
{
    std::vector<std::vector<std::uint8_t>> out;
    while (sink.streamReader().available() >= 1UZ) {
        auto span = sink.streamReader().template get<gr::SpanReleasePolicy::ProcessAll>(1UZ);
        const auto& msg = span[0UZ];
        if (!msg.data.has_value()) {
            continue;
        }
        const auto key = gr::convert_string_domain(std::string_view("pdu_bytes"));
        const auto it = msg.data->find(key);
        if (it == msg.data->end()) {
            continue;
        }
        const auto* tensor = it->second.get_if<gr::Tensor<std::uint8_t>>();
        if (tensor == nullptr) {
            continue;
        }
        out.emplace_back(tensor->begin(), tensor->end());
    }
    return out;
}

std::vector<std::uint8_t> decodeVoice(const std::vector<std::uint8_t>& coded)
{
    bifrost_detail::SuperframeLdpcCodec codec;
    codec.load();
    auto llrs = bifrost_detail::bytesToHardLlrs(coded, coded.size() * 8UZ);
    const auto dec = bifrost_detail::ldpcDecodeSoft(llrs, codec.voice, bifrost_detail::kLdpcDefaultMaxIterations);
    return dec.info_bytes;
}

} // namespace

const suite<"Ptt"> PttSuite = [] {
    "idle_until_key_down_then_sync_and_first_frame"_test = [] {
        BifrostTxHier tx{gr::property_map{
            {"name", std::string("tx_ptt")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 3},
            {"frame_size_samples", kFss},
            {"enable_signing", false},
            {"enable_ldpc", true},
            {"ptt_enable", true}}};
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto audio = tone(static_cast<std::size_t>(kFss));
        expect(tx.processBulk(std::span<const float>(audio.data(), audio.size())) == gr::work::Status::OK);
        expect(drainPdus(sink).empty()) << "no PDU before key-down";

        sendPtt(tx, true);
        expect(tx.processBulk(std::span<const float>(audio.data(), audio.size())) == gr::work::Status::OK);
        const auto first = drainPdus(sink);
        expect(first.size() == 2UZ) << "key-down must emit sync and the first frame";
        expect(first[0].size() == bifrost_detail::kLdpcVoiceCodedBytes);
        expect(first[1].size() == bifrost_detail::kLdpcVoiceCodedBytes);
        const auto sync = decodeVoice(first[0]);
        const auto voice = decodeVoice(first[1]);
        expect(sync.size() >= bifrost_detail::VOICE_FRAME_SIZE);
        expect(voice.size() >= bifrost_detail::VOICE_FRAME_SIZE);
        expect(bifrost_detail::isSyncFrame(std::span<const std::uint8_t>(sync.data(), bifrost_detail::VOICE_FRAME_SIZE)));
        expect(voice[0] == bifrost_detail::FRAME_TYPE_VOICE);

        sendPtt(tx, false);
        expect(tx.processBulk(std::span<const float>{}) == gr::work::Status::OK);
        const auto tail = drainPdus(sink);
        expect(tail.size() == 3UZ) << "key-up finishes the 3-frame superframe and sends the end marker";
        const auto end = decodeVoice(tail.back());
        expect(bifrost_detail::isSyncFrame(std::span<const std::uint8_t>(end.data(), bifrost_detail::VOICE_FRAME_SIZE)))
            << "signing off uses a sync frame as the end marker";

        expect(tx.processBulk(std::span<const float>(audio.data(), audio.size())) == gr::work::Status::OK);
        expect(drainPdus(sink).empty()) << "TX stays stopped after key-up";
        tx.stop();
    };

    "key_up_sends_auth_when_signing_is_on"_test = [] {
        BifrostTxHier tx{gr::property_map{
            {"name", std::string("tx_ptt_signed")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 3},
            {"frame_size_samples", kFss},
            {"enable_signing", true},
            {"private_key_path", std::string("")},
            {"enable_ldpc", true},
            {"ptt_enable", true}}};
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto audio = tone(static_cast<std::size_t>(kFss));
        sendPtt(tx, true);
        expect(tx.processBulk(std::span<const float>(audio.data(), audio.size())) == gr::work::Status::OK);
        const auto first = drainPdus(sink);
        expect(first.size() == 1UZ) << "signed key-down sends the first voice frame and no sync";
        expect(first[0].size() == bifrost_detail::kLdpcVoiceCodedBytes);
        const auto voice = decodeVoice(first[0]);
        expect(voice.size() >= bifrost_detail::VOICE_FRAME_SIZE);
        expect(voice[0] == bifrost_detail::FRAME_TYPE_VOICE);

        sendPtt(tx, false);
        expect(tx.processBulk(std::span<const float>{}) == gr::work::Status::OK);
        const auto tail = drainPdus(sink);
        expect(tail.size() == 3UZ) << "key-up finishes the 3-frame superframe and sends auth";
        expect(tail.back().size() == bifrost_detail::kLdpcAuth64CodedBytes)
            << "signing on uses a 64-byte auth frame as the end marker";
        tx.stop();
    };
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
