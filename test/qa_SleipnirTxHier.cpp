// SPDX-License-Identifier: GPL-3.0-or-later
#include <boost/ut.hpp>

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Sequence.hpp>
#include <gnuradio-4.0/Tensor.hpp>
#include <gnuradio-4.0/Value.hpp>

#include <gnuradio-4.0/sleipnir/SleipnirTxHier.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcSuperframe.hpp>
#include <gnuradio-4.0/sleipnir/detail/OpusVoiceCodec.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

using namespace boost::ut;
using namespace gnuradio4::sleipnir;
namespace sleipnir_detail = gnuradio4::sleipnir::detail;

namespace {

constexpr int kFss = sleipnir_detail::kOpusFrameSamples;

bool hasPendingMessage(gr::MsgPortIn& sink)
{
    return sink.streamReader().available() >= 1UZ;
}

const gr::Tensor<std::uint8_t>* drainFirstPdu(gr::MsgPortIn& sink)
{
    if (!hasPendingMessage(sink)) {
        return nullptr;
    }
    auto               span = sink.streamReader().template get<gr::SpanReleasePolicy::ProcessAll>(1UZ);
    const gr::Message& msg  = span[0UZ];
    if (!msg.data.has_value()) {
        return nullptr;
    }
    const auto& body = msg.data.value();
    const auto  key  = gr::convert_string_domain(std::string_view("pdu_bytes"));
    const auto  it   = body.find(key);
    if (it == body.end()) {
        return nullptr;
    }
    return it->second.get_if<gr::Tensor<std::uint8_t>>();
}

std::vector<std::uint8_t> decodeTxPdu(std::span<const std::uint8_t> coded, bool signed_sf)
{
    sleipnir_detail::SuperframeLdpcCodec codec;
    auto llrs = sleipnir_detail::bytesToHardLlrs(coded, coded.size() * 8UZ);
    return sleipnir_detail::ldpcDecodeSuperframeLlrs(llrs, signed_sf, codec).frames;
}

std::vector<float> tone(std::size_t n, float freq_hz = 440.0F)
{
    std::vector<float> audio(n);
    for (std::size_t i = 0UZ; i < n; ++i) {
        audio[i] = 0.3F * std::sin(2.0F * 3.14159265F * freq_hz * static_cast<float>(i)
                                   / static_cast<float>(sleipnir_detail::kOpusSampleRateHz));
    }
    return audio;
}

} // namespace

const suite<"SleipnirTxHier"> SleipnirTxHierSuite = [] {

    "accepts_float32_audio_via_processBulk"_test = [] {
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_basic")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto audio = tone(static_cast<std::size_t>(2 * kFss));
        const gr::work::Status st = tx.processBulk(
            std::span<const float>(audio.data(), audio.size()));
        expect(st == gr::work::Status::OK) << "processBulk must return OK";
    };

    "emits_superframe_after_accumulating_full_superframe"_test = [] {
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_emit")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 3},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto audio = tone(static_cast<std::size_t>(3 * kFss));
        const gr::work::Status st = tx.processBulk(
            std::span<const float>(audio.data(), audio.size()));
        expect(st == gr::work::Status::OK);
        expect(hasPendingMessage(sink))
            << "superframe message must be emitted after full accumulation";
    };

    "no_message_emitted_before_full_superframe_accumulated"_test = [] {
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_partial")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 4},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto audio = tone(static_cast<std::size_t>(3 * kFss));
        std::ignore = tx.processBulk(std::span<const float>(audio.data(), audio.size()));
        expect(!hasPendingMessage(sink))
            << "no message should be emitted before full superframe is accumulated";
    };

    "callsign_setting_reflected_correctly"_test = [] {
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_cs")},
            {"callsign", std::string("KD9WXY")},
            {"frames_per_superframe", 1},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());

        expect(static_cast<std::string>(tx.callsign) == std::string("KD9WXY"))
            << "callsign must be reflected as set";
    };

    "frames_per_superframe_setting_is_respected"_test = [] {
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_fps")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto a1 = tone(static_cast<std::size_t>(2 * kFss));
        std::ignore = tx.processBulk(std::span<const float>(a1.data(), a1.size()));
        expect(hasPendingMessage(sink)) << "one superframe expected";

        const auto* p1 = drainFirstPdu(sink);
        expect(p1 != nullptr);

        auto a2 = tone(static_cast<std::size_t>(2 * kFss), 550.0F);
        std::ignore = tx.processBulk(std::span<const float>(a2.data(), a2.size()));
        expect(hasPendingMessage(sink)) << "second superframe expected";
    };

    "superframe_payload_contains_frame_data"_test = [] {
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_payload")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto audio = tone(static_cast<std::size_t>(2 * kFss));
        std::ignore = tx.processBulk(std::span<const float>(audio.data(), audio.size()));

        const auto* pdu = drainFirstPdu(sink);
        expect(pdu != nullptr) << "expected superframe PDU";
        if (pdu) {
            expect(pdu->size() > 0UZ) << "superframe payload must be non-empty";
            expect(pdu->size() % sleipnir_detail::kLdpcVoiceCodedBytes == 0UZ)
                << "LDPC-coded payload size should be a multiple of 72 coded voice bytes";
        }
    };

    "opus_encode_produces_nonzero_stored_payload"_test = [] {
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_opus")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 1},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        gr::MsgPortIn sink;
        expect(tx.control_out.connect(sink).has_value());

        auto audio = tone(static_cast<std::size_t>(kFss), 440.0F);
        std::ignore = tx.processBulk(std::span<const float>(audio.data(), audio.size()));

        const auto* pdu = drainFirstPdu(sink);
        expect(pdu != nullptr) << "expected superframe PDU";
        if (pdu) {
            const std::size_t coded_unsigned =
                (1UZ + sleipnir_detail::VOICE_FRAMES_PER_SF) * sleipnir_detail::kLdpcVoiceCodedBytes;
            expect(pdu->size() == coded_unsigned)
                << "unexpected coded superframe size " << pdu->size();
            const auto decoded = decodeTxPdu(std::span<const std::uint8_t>(pdu->data(), pdu->size()), false);
            expect(decoded.size() == sleipnir_detail::SYNC_FRAME_SIZE
                                   + sleipnir_detail::VOICE_FRAMES_PER_SF * sleipnir_detail::VOICE_FRAME_SIZE)
                << "decoded superframe size " << decoded.size();
            expect(sleipnir_detail::isSyncFrame(std::span<const std::uint8_t>(decoded.data(), sleipnir_detail::SYNC_FRAME_SIZE)));

            const std::size_t voice0 = sleipnir_detail::SYNC_FRAME_SIZE;
            expect(decoded[voice0] == sleipnir_detail::FRAME_TYPE_VOICE);
            bool any_nonzero = false;
            for (std::size_t b = 1UZ; b <= sleipnir_detail::OPUS_STORED_BYTES; ++b) {
                if (decoded[voice0 + b] != 0U) {
                    any_nonzero = true;
                    break;
                }
            }
            expect(any_nonzero) << "Opus payload must not be all zeros for a tone input";

            // Placeholder mapping copied raw samples into payload bytes; a real
            // Opus packet starts with a TOC byte that is not a PCM sample.
            sleipnir_detail::OpusVoiceDecoder dec;
            std::vector<float> pcm(static_cast<std::size_t>(kFss), 0.0F);
            const bool ok = dec.decodeFrame(
                std::span<const std::uint8_t>(decoded.data() + voice0 + 1, sleipnir_detail::OPUS_STORED_BYTES),
                std::span<float>(pcm));
            expect(ok) << "stored payload must decode as a real Opus packet";
            double energy = 0.0;
            for (float s : pcm) {
                energy += static_cast<double>(s) * static_cast<double>(s);
            }
            expect(energy > 1.0e-4) << "decoded Opus frame must contain audio energy";
        }
        tx.stop();
    };
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
