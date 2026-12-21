// SPDX-License-Identifier: GPL-3.0-or-later
#include <boost/ut.hpp>

#include <gnuradio-4.0/sleipnir/detail/LdpcCodec.hpp>
#include <gnuradio-4.0/sleipnir/detail/LdpcSuperframe.hpp>
#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

using namespace boost::ut;
namespace sleipnir_detail = gnuradio4::sleipnir::detail;

namespace {

constexpr int kKnownBitErrors = 8;

void flipBitMsb(std::vector<std::uint8_t>& bytes, std::size_t bit)
{
    bytes[bit / 8UZ] = static_cast<std::uint8_t>(
        bytes[bit / 8UZ] ^ static_cast<std::uint8_t>(1U << (7U - static_cast<unsigned>(bit % 8UZ))));
}

} // namespace

const suite<"LdpcCrc"> LdpcCrcSuite = [] {
    "ldpc_encode_decode_roundtrip_no_noise"_test = [] {
        auto voice = sleipnir_detail::loadLdpcMatrixWithGenerator(sleipnir_detail::kLdpcVoiceMatrix);
        expect(voice.n == 576UZ);
        expect(voice.k == 384UZ);

        std::array<std::uint8_t, 40> opus{};
        opus.fill(0x5AU);
        auto frame = sleipnir_detail::buildVoiceFrame(opus, 1);
        const auto coded = sleipnir_detail::ldpcEncodeBytes(frame, voice);
        expect(coded.size() == sleipnir_detail::kLdpcVoiceCodedBytes);

        const auto llr = sleipnir_detail::bytesToHardLlrs(coded, voice.n);
        const auto dec = sleipnir_detail::ldpcDecodeSoft(llr, voice, sleipnir_detail::kLdpcDefaultMaxIterations);
        expect(dec.success) << "noiseless LDPC decode must succeed";
        expect(dec.info_bytes.size() >= frame.size());
        expect(std::equal(frame.begin(), frame.end(), dec.info_bytes.begin()))
            << "decoded information bits must match the transmitted frame";
        expect(sleipnir_detail::checkFrameCrc(
            std::span<const std::uint8_t>(dec.info_bytes.data(), frame.size())));
    };

    "ldpc_corrects_known_bit_errors"_test = [] {
        auto voice = sleipnir_detail::loadLdpcMatrixWithGenerator(sleipnir_detail::kLdpcVoiceMatrix);
        std::array<std::uint8_t, 40> opus{};
        for (std::size_t i = 0UZ; i < opus.size(); ++i) {
            opus[i] = static_cast<std::uint8_t>(0xA0U + i);
        }
        auto frame = sleipnir_detail::buildVoiceFrame(opus, 2);
        auto coded = sleipnir_detail::ldpcEncodeBytes(frame, voice);

        for (int i = 0; i < kKnownBitErrors; ++i) {
            flipBitMsb(coded, static_cast<std::size_t>(i * 17));
        }

        const auto llr = sleipnir_detail::bytesToHardLlrs(coded, voice.n);
        const auto dec = sleipnir_detail::ldpcDecodeSoft(llr, voice, sleipnir_detail::kLdpcDefaultMaxIterations);
        expect(dec.success) << "LDPC must correct " << kKnownBitErrors << " bit errors";
        expect(std::equal(frame.begin(), frame.end(), dec.info_bytes.begin()))
            << "corrected frame must match the original payload";
    };

    "crc16_catches_corrupted_payload"_test = [] {
        std::array<std::uint8_t, 40> opus{};
        opus.fill(0x3CU);
        auto frame = sleipnir_detail::buildVoiceFrame(opus, 3);
        expect(sleipnir_detail::checkFrameCrc(frame)) << "fresh frame CRC must pass";
        expect(frame[sleipnir_detail::FRAME_VERSION_OFFSET] == sleipnir_detail::FRAME_FORMAT_VERSION);

        frame[10] = static_cast<std::uint8_t>(frame[10] ^ 0xFFU);
        expect(!sleipnir_detail::checkFrameCrc(frame))
            << "CRC-16 must reject a corrupted Opus payload byte";
    };
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
