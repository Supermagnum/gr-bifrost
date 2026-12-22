// SPDX-License-Identifier: GPL-3.0-or-later
#include <boost/ut.hpp>

#include <gnuradio-4.0/bifrost/detail/LdpcSuperframe.hpp>

#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

using namespace boost::ut;
namespace bifrost_detail = gnuradio4::bifrost::detail;

const suite<"QpskMap"> QpskMapSuite = [] {
    "gray_qpsk_map_matches_bit_pairs"_test = [] {
        const std::vector<std::uint8_t> bytes{0x1BU}; // 00 01 10 11
        const auto symbols = bifrost_detail::bytesToQpsk(bytes);
        const float s = 1.0F / std::sqrt(2.0F);
        expect(symbols.size() == 4UZ);
        expect(std::abs(symbols[0] - std::complex<float>(s, s)) < 1.0e-6F);
        expect(std::abs(symbols[1] - std::complex<float>(s, -s)) < 1.0e-6F);
        expect(std::abs(symbols[2] - std::complex<float>(-s, s)) < 1.0e-6F);
        expect(std::abs(symbols[3] - std::complex<float>(-s, -s)) < 1.0e-6F);

        const auto llr = bifrost_detail::qpskSymbolsToLlrs(symbols, 0.1F);
        expect(llr.size() == 8UZ);
        expect(llr[0] > 0.0F); // bit 0
        expect(llr[1] > 0.0F);
        expect(llr[2] > 0.0F); // bit 0
        expect(llr[3] < 0.0F); // bit 1
        expect(llr[4] < 0.0F); // bit 1
        expect(llr[5] > 0.0F); // bit 0
        expect(llr[6] < 0.0F);
        expect(llr[7] < 0.0F);
    };
};

int main()
{
    return boost::ut::cfg<boost::ut::override>.run();
}
