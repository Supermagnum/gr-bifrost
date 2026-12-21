// SPDX-License-Identifier: GPL-3.0-or-later
#include <boost/ut.hpp>

#include <gnuradio-4.0/Block.hpp>
#include <gnuradio-4.0/Message.hpp>
#include <gnuradio-4.0/Port.hpp>
#include <gnuradio-4.0/Sequence.hpp>
#include <gnuradio-4.0/Tensor.hpp>
#include <gnuradio-4.0/Value.hpp>

#include <gnuradio-4.0/sleipnir/SleipnirRxHier.hpp>
#include <gnuradio-4.0/sleipnir/SleipnirTxHier.hpp>
#include <gnuradio-4.0/sleipnir/detail/FrameSync.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcSuperframe.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <algorithm>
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

std::vector<std::uint8_t> decodeCodedPdu(std::span<const std::uint8_t> coded, bool signed_sf)
{
    sleipnir_detail::SuperframeLdpcCodec codec;
    auto llrs = sleipnir_detail::bytesToHardLlrs(coded, coded.size() * 8UZ);
    return sleipnir_detail::ldpcDecodeSuperframeLlrs(llrs, signed_sf, codec).frames;
}

gr::Message makeDecodedPdu(std::vector<std::uint8_t> data)
{
    gr::property_map body;
    body[gr::convert_string_domain(std::string_view("pdu_bytes"))]
        = gr::pmt::Value(gr::Tensor<std::uint8_t>(std::move(data)));
    gr::Message msg;
    msg.cmd  = gr::message::Command::Notify;
    msg.data = std::move(body);
    return msg;
}

bool readStatusFromSink(gr::MsgPortIn& sink, float& fer_out, bool& sync_out,
                        gr::Size_t& errors_out, gr::Size_t& total_out)
{
    if (sink.streamReader().available() < 1UZ) {
        return false;
    }
    auto               span = sink.streamReader().template get<gr::SpanReleasePolicy::ProcessAll>(1UZ);
    const gr::Message& msg  = span[0UZ];
    if (!msg.data.has_value()) {
        return false;
    }
    const auto& body = msg.data.value();

    auto getFloat = [&](std::string_view k) -> float {
        const auto it = body.find(gr::convert_string_domain(k));
        if (it == body.end()) {
            return 0.0F;
        }
        if (const auto* v = it->second.get_if<float>()) {
            return *v;
        }
        return 0.0F;
    };
    auto getBool = [&](std::string_view k) -> bool {
        const auto it = body.find(gr::convert_string_domain(k));
        if (it == body.end()) {
            return false;
        }
        if (const auto* v = it->second.get_if<bool>()) {
            return *v;
        }
        return false;
    };
    auto getSize = [&](std::string_view k) -> gr::Size_t {
        const auto it = body.find(gr::convert_string_domain(k));
        if (it == body.end()) {
            return gr::Size_t{0U};
        }
        if (const auto* v = it->second.get_if<gr::Size_t>()) {
            return *v;
        }
        return gr::Size_t{0U};
    };

    fer_out    = getFloat("fer");
    sync_out   = getBool("sync_detected");
    errors_out = getSize("frame_errors");
    total_out  = getSize("total_frames");
    return true;
}

std::vector<std::uint8_t> buildValidFrames(std::size_t n_frames, std::uint8_t fill = 0x55U)
{
    std::vector<std::uint8_t> buf(n_frames * sleipnir_detail::VOICE_FRAME_SIZE, fill);
    for (std::size_t f = 0UZ; f < n_frames; ++f) {
        auto frame = std::span<std::uint8_t>(buf.data() + f * sleipnir_detail::VOICE_FRAME_SIZE,
                                            sleipnir_detail::VOICE_FRAME_SIZE);
        frame[0] = sleipnir_detail::FRAME_TYPE_VOICE;
        frame[sleipnir_detail::FRAME_VERSION_OFFSET] = sleipnir_detail::FRAME_FORMAT_VERSION;
        sleipnir_detail::appendFrameCrc(frame);
    }
    return buf;
}

const gr::Tensor<std::uint8_t>* drainFirstPdu(gr::MsgPortIn& sink)
{
    if (sink.streamReader().available() < 1UZ) {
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

std::vector<float> tone(std::size_t n, float freq_hz = 440.0F)
{
    std::vector<float> audio(n);
    for (std::size_t i = 0UZ; i < n; ++i) {
        audio[i] = 0.3F * std::sin(2.0F * 3.14159265F * freq_hz * static_cast<float>(i)
                                   / static_cast<float>(sleipnir_detail::kOpusSampleRateHz));
    }
    return audio;
}

double rms(const std::vector<float>& x)
{
    if (x.empty()) {
        return 0.0;
    }
    double acc = 0.0;
    for (float s : x) {
        acc += static_cast<double>(s) * static_cast<double>(s);
    }
    return std::sqrt(acc / static_cast<double>(x.size()));
}

} // namespace

const suite<"SleipnirRxHier"> SleipnirRxHierSuite = [] {

    "outputs_silence_when_no_valid_frame_received"_test = [] {
        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_silence")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn status_sink;
        expect(rx.status_out.connect(status_sink).has_value());

        expect(rx._audio_buf.empty()) << "audio buffer must be empty before any message";
        expect(status_sink.streamReader().available() == 0UZ)
            << "no status should be present before any message is processed";
    };

    "after_valid_ldpc_decoded_message_outputs_audio_samples"_test = [] {
        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_audio")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn status_sink;
        expect(rx.status_out.connect(status_sink).has_value());

        auto frames = buildValidFrames(3UZ, 0xC0U);
        rx.handleLdpcDecodedPdu(makeDecodedPdu(frames));

        float      fer   = 0.0F;
        bool       sync  = false;
        gr::Size_t errs  = gr::Size_t{0U};
        gr::Size_t total = gr::Size_t{0U};
        expect(readStatusFromSink(status_sink, fer, sync, errs, total))
            << "status_out message expected after receiving LDPC decoded PDU";
        expect(static_cast<std::size_t>(total) == 3UZ)
            << "expected 3 total frames received";
        expect(rx.availableAudio() == 3UZ * static_cast<std::size_t>(sleipnir_detail::kOpusFrameSamples))
            << "each voice frame must expand to 1920 decoded samples";
    };

    "status_out_emitted_with_correct_fer_fields"_test = [] {
        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_fer")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn status_sink;
        expect(rx.status_out.connect(status_sink).has_value());

        std::vector<std::uint8_t> mixed;
        auto valid = buildValidFrames(2UZ, 0x01U);
        mixed.insert(mixed.end(), valid.begin(), valid.end());
        std::vector<std::uint8_t> bad(2UZ * sleipnir_detail::VOICE_FRAME_SIZE, 0x42U);
        mixed.insert(mixed.end(), bad.begin(), bad.end());

        rx.handleLdpcDecodedPdu(makeDecodedPdu(mixed));

        float      fer   = 0.0F;
        bool       sync  = false;
        gr::Size_t errs  = gr::Size_t{0U};
        gr::Size_t total = gr::Size_t{0U};
        expect(readStatusFromSink(status_sink, fer, sync, errs, total));
        expect(static_cast<std::size_t>(total) == 4UZ) << "total_frames must be 4";
        expect(static_cast<std::size_t>(errs) == 2UZ)  << "frame_errors must be 2";
        expect(fer > 0.45F && fer < 0.55F)
            << "FER should be 0.5 but got " << fer;
    };

    "status_out_sync_detected_true_when_sync_frame_present"_test = [] {
        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_sync")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn status_sink;
        expect(rx.status_out.connect(status_sink).has_value());

        auto sync_frame = sleipnir_detail::buildSyncFrame(0U);
        std::vector<std::uint8_t> payload(sync_frame.begin(), sync_frame.end());
        auto vf = sleipnir_detail::buildVoiceFrame(
            std::span<const std::uint8_t>(std::vector<std::uint8_t>(40U, 0xAAU)),
            1);
        payload.insert(payload.end(), vf.begin(), vf.end());

        rx.handleLdpcDecodedPdu(makeDecodedPdu(payload));

        float      fer   = 0.0F;
        bool       sync  = false;
        gr::Size_t errs  = gr::Size_t{0U};
        gr::Size_t total = gr::Size_t{0U};
        expect(readStatusFromSink(status_sink, fer, sync, errs, total));
        expect(sync) << "sync_detected must be true when sync frame is in the payload";
    };

    "zero_fer_when_all_frames_valid"_test = [] {
        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_zero_fer")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn status_sink;
        expect(rx.status_out.connect(status_sink).has_value());

        auto frames = buildValidFrames(5UZ, 0x11U);
        rx.handleLdpcDecodedPdu(makeDecodedPdu(frames));

        float      fer   = 1.0F;
        bool       sync  = false;
        gr::Size_t errs  = gr::Size_t{1U};
        gr::Size_t total = gr::Size_t{0U};
        expect(readStatusFromSink(status_sink, fer, sync, errs, total));
        expect(static_cast<std::size_t>(errs) == 0UZ) << "no frame errors expected";
        expect(fer < 0.001F) << "FER must be 0.0 when all frames are valid";
    };

    "opus_roundtrip_tx_rx_recovers_audio_energy"_test = [] {
        constexpr int kFss = sleipnir_detail::kOpusFrameSamples;
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_rt")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_rt")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());
        rx.start();

        gr::MsgPortIn tx_sink;
        expect(tx.control_out.connect(tx_sink).has_value());
        gr::MsgPortIn status_sink;
        expect(rx.status_out.connect(status_sink).has_value());

        auto audio = tone(static_cast<std::size_t>(2 * kFss), 440.0F);
        std::ignore = tx.processBulk(std::span<const float>(audio.data(), audio.size()));
        const auto* pdu = drainFirstPdu(tx_sink);
        expect(pdu != nullptr);
        if (pdu) {
            std::vector<std::uint8_t> bytes(pdu->data(), pdu->data() + pdu->size());
            rx.handleLdpcDecodedPdu(makeDecodedPdu(std::move(bytes)));
        }

        expect(rx.availableAudio() >= static_cast<std::size_t>(sleipnir_detail::VOICE_FRAMES_PER_SF)
                                          * static_cast<std::size_t>(kFss))
            << "RX must emit one 40 ms PCM frame per voice frame";
        expect(rms(rx._audio_buf) > 0.01) << "decoded audio must not be silence";
        tx.stop();
        rx.stop();
    };

    "correlates_misaligned_sync_and_decodes"_test = [] {
        constexpr int kFss = sleipnir_detail::kOpusFrameSamples;
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_mis")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 1},
            {"frame_size_samples", kFss},
            {"enable_signing", false}}};
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_mis")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());
        rx.start();

        gr::MsgPortIn tx_sink, status_sink;
        expect(tx.control_out.connect(tx_sink).has_value());
        expect(rx.status_out.connect(status_sink).has_value());

        auto audio = tone(static_cast<std::size_t>(kFss));
        std::ignore = tx.processBulk(std::span<const float>(audio.data(), audio.size()));
        const auto* pdu = drainFirstPdu(tx_sink);
        expect(pdu != nullptr);
        if (pdu) {
            auto decoded = decodeCodedPdu(std::span<const std::uint8_t>(pdu->data(), pdu->size()), false);
            std::vector<std::uint8_t> mis(5UZ, 0x11U);
            mis.insert(mis.end(), decoded.begin(), decoded.end());
            rx.handleLdpcDecodedPdu(makeDecodedPdu(std::move(mis)));
        }

        float fer = 0.0F; bool sync = false; gr::Size_t errs{}, total{};
        expect(readStatusFromSink(status_sink, fer, sync, errs, total));
        expect(sync) << "RX must detect sync after correlating a misaligned PDU";
        expect(rms(rx._audio_buf) > 0.01) << "realigned frames must decode to audio";
        tx.stop();
        rx.stop();
    };

    "plc_used_instead_of_silence_on_lost_frame"_test = [] {
        constexpr int kFss = sleipnir_detail::kOpusFrameSamples;
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_plc")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", true}}}; // auth frame prepended; no sync frame
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_plc")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", false}}};
        rx.init(std::make_shared<gr::Sequence>());
        rx.start();

        gr::MsgPortIn tx_sink, status_sink;
        expect(tx.control_out.connect(tx_sink).has_value());
        expect(rx.status_out.connect(status_sink).has_value());

        auto audio = tone(static_cast<std::size_t>(2 * kFss));
        std::ignore = tx.processBulk(std::span<const float>(audio.data(), audio.size()));
        const auto* pdu = drainFirstPdu(tx_sink);
        expect(pdu != nullptr);
        if (!pdu) {
            return;
        }
        auto bytes = decodeCodedPdu(std::span<const std::uint8_t>(pdu->data(), pdu->size()),
                                    sleipnir_detail::looksLikeCodedSignedSuperframeBytes(pdu->size()));
        // Decode the first superframe so the Opus decoder has state for PLC.
        rx.handleLdpcDecodedPdu(makeDecodedPdu(bytes));
        expect(rms(rx._audio_buf) > 0.01);
        rx._audio_buf.clear();
        rx._audio_read = 0UZ;

        // Corrupt the first voice frame type so RX treats it as lost.
        // Signed TX prepends a 64-byte auth frame; the first voice frame follows it.
        const std::size_t voice0 = sleipnir_detail::looksLikeSignedSuperframe(
                                       std::span<const std::uint8_t>(bytes.data(), bytes.size()))
            ? sleipnir_detail::AUTH_FRAME_SIZE
            : 0UZ;
        bytes[voice0] = 0x42U;
        rx.handleLdpcDecodedPdu(makeDecodedPdu(std::move(bytes)));
        expect(rx.availableAudio() >= static_cast<std::size_t>(kFss));
        expect(rms(rx._audio_buf) > 1.0e-4)
            << "lost frames must use Opus PLC rather than digital silence";
        tx.stop();
        rx.stop();
    };
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
