// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_DETAIL_LDPCCODEC_HPP
#define GNURADIO4_SLEIPNIR_DETAIL_LDPCCODEC_HPP

// Soft-decision LDPC codec using the existing alist matrices.
// Decoder: belief-propagation sum-product (default) or min-sum.
// LLR convention matches python/sleipnir/ldpc_utils.py:
//   positive LLR => bit 0, negative LLR => bit 1.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gnuradio4::sleipnir::detail {

inline constexpr int kLdpcDefaultMaxIterations = 20;

enum class LdpcAlgorithm { SumProduct, MinSum };

struct LdpcMatrix {
    std::size_t                         n{0UZ};
    std::size_t                         m{0UZ};
    std::size_t                         k{0UZ};
    std::vector<std::vector<int>>       check_neighbors{};
    std::vector<std::vector<int>>       var_neighbors{};
    std::vector<std::vector<std::uint8_t>> G{}; // k x n, systematic [I | P]
};

inline std::filesystem::path resolveLdpcMatrixPath(std::string_view path_in)
{
    namespace fs = std::filesystem;
    const fs::path given{std::string(path_in)};
    if (given.empty()) {
        return {};
    }
    if (fs::exists(given)) {
        return given;
    }
    fs::path cur = fs::current_path();
    for (int i = 0; i < 6; ++i) {
        const fs::path cand = cur / given;
        if (fs::exists(cand)) {
            return cand;
        }
        if (!cur.has_parent_path() || cur == cur.parent_path()) {
            break;
        }
        cur = cur.parent_path();
    }
    return given;
}

inline std::vector<int> parseIntLine(const std::string& line)
{
    std::vector<int> out;
    std::istringstream ss(line);
    int v = 0;
    while (ss >> v) {
        out.push_back(v);
    }
    return out;
}

inline LdpcMatrix loadLdpcAlist(std::string_view path_in)
{
    const auto path = resolveLdpcMatrixPath(path_in);
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot open LDPC alist: " + path.string());
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            lines.push_back(line);
        }
    }
    if (lines.size() < 4UZ) {
        throw std::runtime_error("LDPC alist too short: " + path.string());
    }
    const auto hdr = parseIntLine(lines[0]);
    if (hdr.size() < 2UZ || hdr[0] <= 0 || hdr[1] <= 0 || hdr[1] >= hdr[0]) {
        throw std::runtime_error("LDPC alist header is not n m with n>m: " + path.string());
    }
    LdpcMatrix mx;
    mx.n = static_cast<std::size_t>(hdr[0]);
    mx.m = static_cast<std::size_t>(hdr[1]);
    mx.k = mx.n - mx.m;
    mx.check_neighbors.assign(mx.m, {});
    mx.var_neighbors.assign(mx.n, {});

    // Lines 5 .. 5+n-1 (1-based file lines after the 4 header lines): column connections.
    for (std::size_t col = 0UZ; col < mx.n; ++col) {
        const std::size_t idx = 4UZ + col;
        if (idx >= lines.size()) {
            break;
        }
        for (int row1 : parseIntLine(lines[idx])) {
            const int row = row1 - 1;
            if (row >= 0 && static_cast<std::size_t>(row) < mx.m) {
                mx.var_neighbors[col].push_back(row);
            }
        }
    }
    for (std::size_t row = 0UZ; row < mx.m; ++row) {
        const std::size_t idx = 4UZ + mx.n + row;
        if (idx >= lines.size()) {
            break;
        }
        for (int col1 : parseIntLine(lines[idx])) {
            const int col = col1 - 1;
            if (col >= 0 && static_cast<std::size_t>(col) < mx.n) {
                mx.check_neighbors[row].push_back(col);
            }
        }
    }
    // Fill any missing undirected edges from the other list.
    for (std::size_t col = 0UZ; col < mx.n; ++col) {
        for (int row : mx.var_neighbors[col]) {
            auto& nbrs = mx.check_neighbors[static_cast<std::size_t>(row)];
            if (std::find(nbrs.begin(), nbrs.end(), static_cast<int>(col)) == nbrs.end()) {
                nbrs.push_back(static_cast<int>(col));
            }
        }
    }
    for (std::size_t row = 0UZ; row < mx.m; ++row) {
        for (int col : mx.check_neighbors[row]) {
            auto& nbrs = mx.var_neighbors[static_cast<std::size_t>(col)];
            if (std::find(nbrs.begin(), nbrs.end(), static_cast<int>(row)) == nbrs.end()) {
                nbrs.push_back(static_cast<int>(row));
            }
        }
    }
    return mx;
}

inline std::vector<std::uint8_t> ldpcDenseRow(const LdpcMatrix& mx, std::size_t row)
{
    std::vector<std::uint8_t> r(mx.n, 0U);
    for (int col : mx.check_neighbors[row]) {
        r[static_cast<std::size_t>(col)] = 1U;
    }
    return r;
}

inline void computeGeneratorMatrix(LdpcMatrix& mx)
{
    const std::size_t n = mx.n;
    const std::size_t m = mx.m;
    const std::size_t k = mx.k;
    std::vector<std::vector<std::uint8_t>> H(m);
    for (std::size_t r = 0UZ; r < m; ++r) {
        H[r] = ldpcDenseRow(mx, r);
    }

    // Gaussian elimination so the last m columns become identity: H = [P^T | I].
    for (std::size_t i = 0UZ; i < m; ++i) {
        std::size_t pivot = i;
        bool found = false;
        for (std::size_t j = i; j < m; ++j) {
            if (H[j][k + i] == 1U) {
                pivot = j;
                found = true;
                break;
            }
        }
        if (!found) {
            for (std::size_t j = 0UZ; j < m; ++j) {
                if (H[j][k + i] == 1U) {
                    pivot = j;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            throw std::runtime_error("LDPC H is rank deficient; cannot build generator");
        }
        if (pivot != i) {
            std::swap(H[i], H[pivot]);
        }
        for (std::size_t j = 0UZ; j < m; ++j) {
            if (j != i && H[j][k + i] == 1U) {
                for (std::size_t c = 0UZ; c < n; ++c) {
                    H[j][c] = static_cast<std::uint8_t>(H[j][c] ^ H[i][c]);
                }
            }
        }
    }

    mx.G.assign(k, std::vector<std::uint8_t>(n, 0U));
    for (std::size_t i = 0UZ; i < k; ++i) {
        mx.G[i][i] = 1U;
        for (std::size_t p = 0UZ; p < m; ++p) {
            mx.G[i][k + p] = H[p][i];
        }
    }
}

inline LdpcMatrix loadLdpcMatrixWithGenerator(std::string_view path)
{
    LdpcMatrix mx = loadLdpcAlist(path);
    computeGeneratorMatrix(mx);
    return mx;
}

inline void bytesToBitsMsb(std::span<const std::uint8_t> bytes, std::span<std::uint8_t> bits)
{
    const std::size_t nbits = bits.size();
    for (std::size_t i = 0UZ; i < nbits; ++i) {
        const std::size_t bi = i / 8UZ;
        const std::uint8_t b = (bi < bytes.size()) ? bytes[bi] : 0U;
        bits[i] = static_cast<std::uint8_t>((b >> (7U - static_cast<unsigned>(i % 8UZ))) & 1U);
    }
}

inline void bitsToBytesMsb(std::span<const std::uint8_t> bits, std::span<std::uint8_t> bytes)
{
    std::fill(bytes.begin(), bytes.end(), static_cast<std::uint8_t>(0));
    for (std::size_t i = 0UZ; i < bits.size(); ++i) {
        if (bits[i] != 0U) {
            bytes[i / 8UZ] = static_cast<std::uint8_t>(
                bytes[i / 8UZ] | static_cast<std::uint8_t>(1U << (7U - static_cast<unsigned>(i % 8UZ))));
        }
    }
}

inline std::vector<std::uint8_t> ldpcEncodeBits(std::span<const std::uint8_t> info_bits, const LdpcMatrix& mx)
{
    if (mx.G.size() != mx.k) {
        throw std::runtime_error("LDPC generator matrix is not initialised");
    }
    std::vector<std::uint8_t> info(mx.k, 0U);
    const std::size_t copy_n = std::min(info_bits.size(), mx.k);
    std::copy_n(info_bits.begin(), copy_n, info.begin());
    std::vector<std::uint8_t> code(mx.n, 0U);
    for (std::size_t j = 0UZ; j < mx.n; ++j) {
        std::uint8_t acc = 0U;
        for (std::size_t i = 0UZ; i < mx.k; ++i) {
            acc = static_cast<std::uint8_t>(acc ^ static_cast<std::uint8_t>(info[i] & mx.G[i][j]));
        }
        code[j] = acc;
    }
    return code;
}

inline std::vector<std::uint8_t> ldpcEncodeBytes(std::span<const std::uint8_t> info_bytes, const LdpcMatrix& mx)
{
    std::vector<std::uint8_t> bits(mx.k, 0U);
    bytesToBitsMsb(info_bytes, bits);
    const auto code = ldpcEncodeBits(bits, mx);
    std::vector<std::uint8_t> out((mx.n + 7UZ) / 8UZ, 0U);
    bitsToBytesMsb(code, out);
    return out;
}

inline bool ldpcSyndromeZero(std::span<const std::uint8_t> hard_bits, const LdpcMatrix& mx)
{
    for (std::size_t row = 0UZ; row < mx.m; ++row) {
        std::uint8_t s = 0U;
        for (int col : mx.check_neighbors[row]) {
            s = static_cast<std::uint8_t>(s ^ hard_bits[static_cast<std::size_t>(col)]);
        }
        if (s != 0U) {
            return false;
        }
    }
    return true;
}

struct LdpcDecodeResult {
    std::vector<std::uint8_t> info_bits{};
    std::vector<std::uint8_t> info_bytes{};
    bool                      success{false};
    int                       iterations{0};
};

inline LdpcDecodeResult ldpcDecodeSoft(std::span<const float> llr_in,
                                       const LdpcMatrix&      mx,
                                       int                    max_iter = kLdpcDefaultMaxIterations,
                                       LdpcAlgorithm          algorithm = LdpcAlgorithm::SumProduct,
                                       float                  min_sum_scale = 0.75F)
{
    LdpcDecodeResult out;
    const std::size_t n = mx.n;
    const std::size_t m = mx.m;
    std::vector<float> llr(n, 0.0F);
    const std::size_t copy_n = std::min(llr_in.size(), n);
    for (std::size_t i = 0UZ; i < copy_n; ++i) {
        llr[i] = std::clamp(llr_in[i], -50.0F, 50.0F);
    }

    std::vector<std::vector<float>> VN(n, std::vector<float>(m, 0.0F));
    std::vector<std::vector<float>> CN(m, std::vector<float>(n, 0.0F));
    for (std::size_t i = 0UZ; i < n; ++i) {
        for (int row : mx.var_neighbors[i]) {
            VN[i][static_cast<std::size_t>(row)] = llr[i];
        }
    }

    std::vector<std::uint8_t> hard(n, 0U);
    int used = 0;
    const int iters = std::max(max_iter, 1);
    for (int iteration = 0; iteration < iters; ++iteration) {
        used = iteration + 1;
        if (algorithm == LdpcAlgorithm::MinSum) {
            for (std::size_t row = 0UZ; row < m; ++row) {
                const auto& nbrs = mx.check_neighbors[row];
                for (int col : nbrs) {
                    float min_abs = 1.0e30F;
                    float sign_prod = 1.0F;
                    int count = 0;
                    for (int other : nbrs) {
                        if (other == col) {
                            continue;
                        }
                        const float msg = VN[static_cast<std::size_t>(other)][row];
                        min_abs = std::min(min_abs, std::fabs(msg));
                        sign_prod *= (msg >= 0.0F) ? 1.0F : -1.0F;
                        ++count;
                    }
                    CN[row][static_cast<std::size_t>(col)] =
                        (count == 0) ? 0.0F : (min_sum_scale * min_abs * sign_prod);
                }
            }
        } else {
            for (std::size_t row = 0UZ; row < m; ++row) {
                const auto& nbrs = mx.check_neighbors[row];
                for (int col : nbrs) {
                    float product = 1.0F;
                    for (int other : nbrs) {
                        if (other == col) {
                            continue;
                        }
                        const float msg = std::clamp(VN[static_cast<std::size_t>(other)][row], -20.0F, 20.0F);
                        float t = std::tanh(msg / 2.0F);
                        t = std::clamp(t, -0.999999F, 0.999999F);
                        product *= t;
                    }
                    product = std::clamp(product, -0.999999F, 0.999999F);
                    CN[row][static_cast<std::size_t>(col)] = 2.0F * std::atanh(product);
                }
            }
        }

        for (std::size_t col = 0UZ; col < n; ++col) {
            for (int row : mx.var_neighbors[col]) {
                float sum = llr[col];
                for (int other : mx.var_neighbors[col]) {
                    if (other != row) {
                        sum += CN[static_cast<std::size_t>(other)][col];
                    }
                }
                VN[col][static_cast<std::size_t>(row)] = sum;
            }
        }

        for (std::size_t col = 0UZ; col < n; ++col) {
            float post = llr[col];
            for (int row : mx.var_neighbors[col]) {
                post += CN[static_cast<std::size_t>(row)][col];
            }
            hard[col] = (post < 0.0F) ? 1U : 0U;
        }
        if (ldpcSyndromeZero(hard, mx)) {
            break;
        }
    }

    out.success = ldpcSyndromeZero(hard, mx);
    out.iterations = used;
    out.info_bits.assign(hard.begin(), hard.begin() + static_cast<std::ptrdiff_t>(mx.k));
    out.info_bytes.assign((mx.k + 7UZ) / 8UZ, 0U);
    bitsToBytesMsb(out.info_bits, out.info_bytes);
    return out;
}

inline std::vector<float> bytesToHardLlrs(std::span<const std::uint8_t> bytes, std::size_t nbits, float confidence = 8.0F)
{
    std::vector<std::uint8_t> bits(nbits, 0U);
    bytesToBitsMsb(bytes, bits);
    std::vector<float> llr(nbits, 0.0F);
    for (std::size_t i = 0UZ; i < nbits; ++i) {
        llr[i] = (bits[i] == 0U) ? confidence : -confidence;
    }
    return llr;
}

} // namespace gnuradio4::sleipnir::detail

#endif
