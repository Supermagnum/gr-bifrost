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
#include <gnuradio-4.0/sleipnir/SuperframeAssembler.hpp>
#include <gnuradio-4.0/sleipnir/SuperframeParser.hpp>
#include <gnuradio-4.0/sleipnir/detail/CryptoHelpers.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcSuperframe.hpp>
#include <gnuradio-4.0/sleipnir/detail/OpusVoiceCodec.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#endif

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

gr::Message makePdu(std::vector<std::uint8_t> data)
{
    gr::property_map body;
    body[gr::convert_string_domain(std::string_view("pdu_bytes"))]
        = gr::pmt::Value(gr::Tensor<std::uint8_t>(std::move(data)));
    gr::Message msg;
    msg.cmd  = gr::message::Command::Notify;
    msg.data = std::move(body);
    return msg;
}

const gr::Tensor<std::uint8_t>* firstPduFromSink(gr::MsgPortIn& sink)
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

bool readSignatureValid(gr::MsgPortIn& sink, bool& valid_out)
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
    const auto  it   = body.find(gr::convert_string_domain(std::string_view("signature_valid")));
    if (it == body.end()) {
        valid_out = false;
        return true;
    }
    if (const auto* v = it->second.get_if<bool>()) {
        valid_out = *v;
        return true;
    }
    valid_out = false;
    return true;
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

struct TestKeys {
    std::filesystem::path dir;
    std::filesystem::path private_pem;
    std::filesystem::path public_store;
};

#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
bool writePemPrivate(EVP_PKEY* pkey, const std::filesystem::path& path)
{
    BIO* bio = BIO_new_file(path.string().c_str(), "w");
    if (bio == nullptr) {
        return false;
    }
    const int ok = PEM_write_bio_PrivateKey(bio, pkey, nullptr, nullptr, 0, nullptr, nullptr);
    BIO_free(bio);
    return ok == 1;
}

bool writePemPublic(EVP_PKEY* pkey, const std::filesystem::path& path)
{
    BIO* bio = BIO_new_file(path.string().c_str(), "w");
    if (bio == nullptr) {
        return false;
    }
    const int ok = PEM_write_bio_PUBKEY(bio, pkey);
    BIO_free(bio);
    return ok == 1;
}

bool generateBrainpoolKey(TestKeys& keys, std::string_view callsign)
{
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr);
    if (ctx == nullptr) {
        return false;
    }
    EVP_PKEY* pkey = nullptr;
    bool      ok   = EVP_PKEY_keygen_init(ctx) == 1
        && EVP_PKEY_CTX_set_group_name(ctx, "brainpoolP256r1") == 1
        && EVP_PKEY_keygen(ctx, &pkey) == 1;
    EVP_PKEY_CTX_free(ctx);
    if (!ok || pkey == nullptr) {
        EVP_PKEY_free(pkey);
        return false;
    }
    // GR4 voice frames embed a 5-character callsign marker; RX looks up that name.
    std::string marker(callsign);
    if (marker.size() > 5UZ) {
        marker.resize(5UZ);
    }
    ok = writePemPrivate(pkey, keys.private_pem)
        && writePemPublic(pkey, keys.public_store / (std::string(callsign) + ".pem"))
        && writePemPublic(pkey, keys.public_store / (marker + ".pem"));
    EVP_PKEY_free(pkey);
    return ok;
}
#endif

bool prepareKeys(TestKeys& keys, std::string_view callsign)
{
    if (!sleipnir_detail::cryptoBackendAvailable()) {
        return false;
    }
#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
    keys.dir         = std::filesystem::temp_directory_path() / "gr_sleipnir_qa_signing";
    keys.public_store = keys.dir / "pub";
    keys.private_pem  = keys.dir / "private.pem";
    std::error_code ec;
    std::filesystem::remove_all(keys.dir, ec);
    std::filesystem::create_directories(keys.public_store, ec);
    return generateBrainpoolKey(keys, callsign);
#else
    (void)keys;
    (void)callsign;
    return false;
#endif
}

void cleanupKeys(const TestKeys& keys)
{
    std::error_code ec;
    if (!keys.dir.empty()) {
        std::filesystem::remove_all(keys.dir, ec);
    }
}

} // namespace

const suite<"SuperframeSigning"> SuperframeSigningSuite = [] {

    "signed_assembler_prepends_64_byte_auth_frame"_test = [] {
        if (!sleipnir_detail::cryptoBackendAvailable()) {
            std::cerr << "SKIP: OpenSSL crypto backend unavailable; signing tests skipped.\n";
            expect(true);
            return;
        }
        TestKeys keys;
        expect(prepareKeys(keys, "N0CALL")) << "failed to generate BrainpoolP256r1 test keys";
        if (keys.private_pem.empty()) {
            return;
        }

        SuperframeAssembler asm_{gr::property_map{
            {"name", std::string("asm_sign")},
            {"callsign", std::string("N0CALL")},
            {"enable_signing", true},
            {"private_key_path", keys.private_pem.string()},
            {"enable_sync_frames", true},
            {"sync_frame_interval", 1}}};
        asm_.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn sink;
        expect(asm_.superframe_out.connect(sink).has_value());

        std::vector<std::uint8_t> opus(24UZ * 40UZ, 0xA5U);
        asm_.handleOpusFramesPdu(makePdu(opus));

        const auto* pdu = firstPduFromSink(sink);
        expect(pdu != nullptr);
        if (pdu) {
            expect(pdu->size() == sleipnir_detail::SIGNED_SUPERFRAME_SIZE)
                << "signed superframe must be 64 + 24*49 bytes, got " << pdu->size();
            expect(sleipnir_detail::looksLikeSignedSuperframe(
                std::span<const std::uint8_t>(pdu->data(), pdu->size())));
            expect(!sleipnir_detail::isSyncFrame(std::span<const std::uint8_t>(pdu->data(), pdu->size())))
                << "sync frames must not be inserted when signing is enabled";
            bool any_sig = false;
            for (std::size_t i = 0UZ; i < sleipnir_detail::AUTH_FRAME_SIZE; ++i) {
                if ((*pdu)[i] != 0U) {
                    any_sig = true;
                    break;
                }
            }
            expect(any_sig) << "auth frame must contain a non-zero ECDSA signature";
        }
        cleanupKeys(keys);
    };

    "signed_tx_rx_valid_signature_accepted"_test = [] {
        if (!sleipnir_detail::cryptoBackendAvailable()) {
            std::cerr << "SKIP: OpenSSL crypto backend unavailable; signing tests skipped.\n";
            expect(true);
            return;
        }
        TestKeys keys;
        expect(prepareKeys(keys, "N0CALL")) << "failed to generate BrainpoolP256r1 test keys";
        if (keys.private_pem.empty()) {
            return;
        }

        constexpr int kFss = sleipnir_detail::kOpusFrameSamples;
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_signed")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", true},
            {"private_key_path", keys.private_pem.string()}}};
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        SuperframeParser parser{gr::property_map{
            {"name", std::string("parser_signed")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", true},
            {"enable_sync_detection", true},
            {"public_key_store_path", keys.public_store.string()}}};
        parser.init(std::make_shared<gr::Sequence>());

        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_signed")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", true},
            {"public_key_store_path", keys.public_store.string()}}};
        rx.init(std::make_shared<gr::Sequence>());
        rx.start();

        gr::MsgPortIn tx_sink, opus_sink, parser_status, rx_status;
        expect(tx.control_out.connect(tx_sink).has_value());
        expect(parser.opus_frames_out.connect(opus_sink).has_value());
        expect(parser.status_out.connect(parser_status).has_value());
        expect(rx.status_out.connect(rx_status).has_value());

        auto audio = tone(static_cast<std::size_t>(2 * kFss));
        std::ignore = tx.processBulk(std::span<const float>(audio.data(), audio.size()));
        const auto* pdu = firstPduFromSink(tx_sink);
        expect(pdu != nullptr) << "signed TX must emit a superframe";
        if (!pdu) {
            cleanupKeys(keys);
            tx.stop();
            rx.stop();
            return;
        }
        const std::size_t coded_signed =
            sleipnir_detail::kLdpcAuth64CodedBytes
            + sleipnir_detail::VOICE_FRAMES_PER_SF * sleipnir_detail::kLdpcVoiceCodedBytes;
        expect(pdu->size() == coded_signed)
            << "signed TX PDU size " << pdu->size();

        std::vector<std::uint8_t> coded(pdu->data(), pdu->data() + pdu->size());
        auto bytes = decodeCodedPdu(coded, true);
        parser.handleLdpcDecodedPdu(makePdu(bytes));
        rx.handleLdpcDecodedPdu(makePdu(coded));

        const auto* opus_out = firstPduFromSink(opus_sink);
        expect(opus_out != nullptr) << "valid signature must be accepted and Opus emitted";
        if (opus_out) {
            expect(opus_out->size() == 24UZ * sleipnir_detail::OPUS_STORED_BYTES);
        }
        bool parser_sig = false;
        expect(readSignatureValid(parser_status, parser_sig));
        expect(parser_sig) << "parser must report signature_valid for a good signature";

        bool rx_sig = false;
        expect(readSignatureValid(rx_status, rx_sig));
        expect(rx_sig) << "RX hier must report signature_valid for a good signature";
        expect(rms(rx._audio_buf) > 0.01) << "valid signed traffic must decode to audio";

        tx.stop();
        rx.stop();
        cleanupKeys(keys);
    };

    "signed_tx_rx_tampered_superframe_rejected"_test = [] {
        if (!sleipnir_detail::cryptoBackendAvailable()) {
            std::cerr << "SKIP: OpenSSL crypto backend unavailable; signing tests skipped.\n";
            expect(true);
            return;
        }
        TestKeys keys;
        expect(prepareKeys(keys, "N0CALL")) << "failed to generate BrainpoolP256r1 test keys";
        if (keys.private_pem.empty()) {
            return;
        }

        SuperframeAssembler asm_{gr::property_map{
            {"name", std::string("asm_tamper")},
            {"callsign", std::string("N0CALL")},
            {"enable_signing", true},
            {"private_key_path", keys.private_pem.string()},
            {"enable_sync_frames", false}}};
        asm_.init(std::make_shared<gr::Sequence>());

        SuperframeParser parser{gr::property_map{
            {"name", std::string("parser_tamper")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", true},
            {"enable_sync_detection", true},
            {"public_key_store_path", keys.public_store.string()}}};
        parser.init(std::make_shared<gr::Sequence>());

        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_tamper")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", true},
            {"public_key_store_path", keys.public_store.string()}}};
        rx.init(std::make_shared<gr::Sequence>());
        rx.start();

        gr::MsgPortIn asm_sink, opus_sink, parser_status, rx_status;
        expect(asm_.superframe_out.connect(asm_sink).has_value());
        expect(parser.opus_frames_out.connect(opus_sink).has_value());
        expect(parser.status_out.connect(parser_status).has_value());
        expect(rx.status_out.connect(rx_status).has_value());

        std::vector<std::uint8_t> opus(24UZ * 40UZ, 0x3CU);
        asm_.handleOpusFramesPdu(makePdu(opus));
        const auto* pdu = firstPduFromSink(asm_sink);
        expect(pdu != nullptr);
        if (!pdu) {
            cleanupKeys(keys);
            rx.stop();
            return;
        }

        std::vector<std::uint8_t> tampered(pdu->data(), pdu->data() + pdu->size());
        expect(tampered.size() == sleipnir_detail::SIGNED_SUPERFRAME_SIZE);
        // Flip one Opus payload byte in the first voice frame (after the auth frame).
        tampered[sleipnir_detail::AUTH_FRAME_SIZE + 1UZ] ^= 0xFFU;

        parser.handleLdpcDecodedPdu(makePdu(tampered));
        rx.handleLdpcDecodedPdu(makePdu(tampered));

        expect(opus_sink.streamReader().available() == 0UZ)
            << "tampered superframe must not emit Opus when signatures are required";
        bool parser_sig = true;
        expect(readSignatureValid(parser_status, parser_sig));
        expect(!parser_sig) << "parser must mark signature_valid=false after tampering";

        bool rx_sig = true;
        expect(readSignatureValid(rx_status, rx_sig));
        expect(!rx_sig) << "RX hier must mark signature_valid=false after tampering";
        expect(rx.availableAudio() == 0UZ)
            << "RX must not decode audio from a tampered signed superframe";

        rx.stop();
        cleanupKeys(keys);
    };

    "require_signatures_rejects_unsigned_superframe"_test = [] {
        SuperframeParser parser{gr::property_map{
            {"name", std::string("parser_unsigned")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", true},
            {"enable_sync_detection", false}}};
        parser.init(std::make_shared<gr::Sequence>());

        gr::MsgPortIn opus_sink, status_sink;
        expect(parser.opus_frames_out.connect(opus_sink).has_value());
        expect(parser.status_out.connect(status_sink).has_value());

        std::vector<std::uint8_t> opus(24UZ * sleipnir_detail::OPUS_BYTES_PER_FRAME, 0x11U);
        auto unsigned_sf = sleipnir_detail::assembleFrames(
            std::span<const std::uint8_t>(opus), "N0CALL", false, 0U);
        parser.handleLdpcDecodedPdu(makePdu(std::move(unsigned_sf)));

        expect(opus_sink.streamReader().available() == 0UZ)
            << "unsigned superframe must be rejected when require_signatures=true";
        bool sig = true;
        expect(readSignatureValid(status_sink, sig));
        expect(!sig);
    };
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
