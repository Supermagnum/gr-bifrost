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
#include <gnuradio-4.0/sleipnir/SuperframeParser.hpp>
#include <gnuradio-4.0/sleipnir/detail/CryptoHelpers.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcSuperframe.hpp>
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

#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
struct TestKeys {
    std::filesystem::path dir;
    std::filesystem::path private_pem;
    std::filesystem::path public_store;
};

bool writePem(EVP_PKEY* pkey, const std::filesystem::path& priv, const std::filesystem::path& pub)
{
    BIO* priv_bio = BIO_new_file(priv.c_str(), "w");
    BIO* pub_bio  = BIO_new_file(pub.c_str(), "w");
    if (priv_bio == nullptr || pub_bio == nullptr) {
        BIO_free(priv_bio);
        BIO_free(pub_bio);
        return false;
    }
    const bool ok = PEM_write_bio_PrivateKey(priv_bio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1
                 && PEM_write_bio_PUBKEY(pub_bio, pkey) == 1;
    BIO_free(priv_bio);
    BIO_free(pub_bio);
    return ok;
}

bool prepareKeys(TestKeys& keys, std::string_view callsign)
{
    keys.dir = std::filesystem::temp_directory_path() / "gr-sleipnir-qa-signed-format";
    std::filesystem::remove_all(keys.dir);
    std::filesystem::create_directories(keys.dir);
    keys.private_pem  = keys.dir / "tx.pem";
    keys.public_store = keys.dir / "store";
    std::filesystem::create_directories(keys.public_store);

    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr);
    if (ctx == nullptr || EVP_PKEY_keygen_init(ctx) <= 0) {
        EVP_PKEY_CTX_free(ctx);
        return false;
    }
    if (EVP_PKEY_CTX_set_group_name(ctx, "brainpoolP256r1") <= 0) {
        EVP_PKEY_CTX_free(ctx);
        return false;
    }
    EVP_PKEY* pkey = nullptr;
    if (EVP_PKEY_generate(ctx, &pkey) <= 0 || pkey == nullptr) {
        EVP_PKEY_CTX_free(ctx);
        return false;
    }
    EVP_PKEY_CTX_free(ctx);
    const auto pub = keys.public_store / (std::string(callsign) + ".pem");
    std::string marker(callsign);
    if (marker.size() > 5UZ) {
        marker.resize(5UZ);
    }
    const auto marker_pub = keys.public_store / (marker + ".pem");
    bool ok = writePem(pkey, keys.private_pem, pub);
    if (ok && marker_pub != pub) {
        BIO* pub_bio = BIO_new_file(marker_pub.c_str(), "w");
        ok = pub_bio != nullptr && PEM_write_bio_PUBKEY(pub_bio, pkey) == 1;
        BIO_free(pub_bio);
    }
    EVP_PKEY_free(pkey);
    return ok;
}

void cleanupKeys(TestKeys& keys)
{
    std::error_code ec;
    std::filesystem::remove_all(keys.dir, ec);
}
#endif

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

gr::Message makeLlrPdu(std::vector<float> llrs)
{
    gr::property_map body;
    body[gr::convert_string_domain(std::string_view("pdu_llrs"))]
        = gr::pmt::Value(gr::Tensor<float>(std::move(llrs)));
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
    const auto  it   = body.find(gr::convert_string_domain(std::string_view("pdu_bytes")));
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
    const auto it = msg.data.value().find(gr::convert_string_domain(std::string_view("signature_valid")));
    if (it == msg.data.value().end()) {
        return false;
    }
    if (const auto* v = it->second.get_if<bool>()) {
        valid_out = *v;
        return true;
    }
    return false;
}

std::vector<float> tone(std::size_t n)
{
    std::vector<float> audio(n);
    for (std::size_t i = 0UZ; i < n; ++i) {
        audio[i] = 0.3F * std::sin(2.0F * 3.14159265F * 440.0F * static_cast<float>(i) / 48000.0F);
    }
    return audio;
}

double rms(const std::vector<float>& x)
{
    if (x.empty()) {
        return 0.0;
    }
    double acc = 0.0;
    for (float v : x) {
        acc += static_cast<double>(v) * static_cast<double>(v);
    }
    return std::sqrt(acc / static_cast<double>(x.size()));
}

} // namespace

const suite<"SignedNewFormat"> SignedNewFormatSuite = [] {
    "signed_tx_rx_passes_with_crc_and_ldpc"_test = [] {
        if (!sleipnir_detail::cryptoBackendAvailable()) {
            std::cerr << "SKIP: OpenSSL crypto backend unavailable; signing tests skipped.\n";
            expect(true);
            return;
        }
#ifndef GR_SLEIPNIR4_HAVE_OPENSSL
        expect(true);
        return;
#else
        TestKeys keys;
        expect(prepareKeys(keys, "N0CALL")) << "failed to generate BrainpoolP256r1 test keys";
        if (keys.private_pem.empty()) {
            return;
        }

        constexpr int kFss = sleipnir_detail::kOpusFrameSamples;
        SleipnirTxHier tx{gr::property_map{
            {"name", std::string("tx_signed_fmt")},
            {"callsign", std::string("N0CALL")},
            {"frames_per_superframe", 2},
            {"frame_size_samples", kFss},
            {"enable_signing", true},
            {"private_key_path", keys.private_pem.string()}}};
        tx.init(std::make_shared<gr::Sequence>());
        tx.start();

        SuperframeParser parser{gr::property_map{
            {"name", std::string("parser_signed_fmt")},
            {"local_callsign", std::string("N0CALL")},
            {"require_signatures", true},
            {"enable_sync_detection", true},
            {"public_key_store_path", keys.public_store.string()}}};
        parser.init(std::make_shared<gr::Sequence>());

        SleipnirRxHier rx{gr::property_map{
            {"name", std::string("rx_signed_fmt")},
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
        expect(pdu != nullptr) << "signed TX must emit a coded superframe";
        if (!pdu) {
            cleanupKeys(keys);
            tx.stop();
            rx.stop();
            return;
        }

        const std::size_t coded_signed =
            sleipnir_detail::kLdpcAuth64CodedBytes
            + sleipnir_detail::VOICE_FRAMES_PER_SF * sleipnir_detail::kLdpcVoiceCodedBytes;
        expect(pdu->size() == coded_signed) << "signed coded TX size " << pdu->size();

        std::vector<std::uint8_t> coded(pdu->data(), pdu->data() + pdu->size());
        auto llrs = sleipnir_detail::bytesToHardLlrs(coded, coded.size() * 8UZ);
        sleipnir_detail::SuperframeLdpcCodec codec;
        auto decoded = sleipnir_detail::ldpcDecodeSuperframeLlrs(llrs, true, codec);
        expect(decoded.all_ok) << "signed LDPC decode must succeed with no noise";
        expect(decoded.frames.size() == sleipnir_detail::SIGNED_SUPERFRAME_SIZE);
        expect(sleipnir_detail::VOICE_FRAME_SIZE == 48UZ);
        const auto voice = sleipnir_detail::signedSuperframeVoiceBytes(decoded.frames);
        expect(voice.size() == sleipnir_detail::VOICE_FRAMES_PER_SF * sleipnir_detail::VOICE_FRAME_SIZE);
        for (std::size_t f = 0UZ; f < sleipnir_detail::VOICE_FRAMES_PER_SF; ++f) {
            const auto frame = voice.subspan(f * sleipnir_detail::VOICE_FRAME_SIZE, sleipnir_detail::VOICE_FRAME_SIZE);
            expect(sleipnir_detail::checkFrameCrc(frame)) << "decoded voice frame CRC must pass";
            expect(frame[sleipnir_detail::FRAME_VERSION_OFFSET] == sleipnir_detail::FRAME_FORMAT_VERSION);
        }

        parser.handleLdpcDecodedPdu(makePdu(decoded.frames));
        rx.handleLdpcDecodedPdu(makeLlrPdu(std::move(llrs)));

        const auto* opus_out = firstPduFromSink(opus_sink);
        expect(opus_out != nullptr) << "valid signature must be accepted after CRC/LDPC";
        bool parser_sig = false;
        expect(readSignatureValid(parser_status, parser_sig));
        expect(parser_sig) << "parser must accept the signature over the new frame format";

        bool rx_sig = false;
        expect(readSignatureValid(rx_status, rx_sig));
        expect(rx_sig) << "RX LLR path must accept the signature over the new frame format";
        expect(rms(rx._audio_buf) > 0.01) << "signed TX to RX must recover audio";

        tx.stop();
        rx.stop();
        cleanupKeys(keys);
#endif
    };
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
