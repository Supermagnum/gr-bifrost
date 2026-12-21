// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef GNURADIO4_SLEIPNIR_DETAIL_CRYPTOHELPERS_HPP
#define GNURADIO4_SLEIPNIR_DETAIL_CRYPTOHELPERS_HPP

// C++ counterpart of python/sleipnir/crypto_helpers.py ECDSA helpers.
// BrainpoolP256r1, SHA-256, 64-byte signature (r || s, 32 bytes each).
// Signing and verification follow the Python helpers: SHA-256 the payload,
// then ECDSA-SHA256 over that digest.

#include <gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
#include <openssl/bn.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#endif

namespace gnuradio4::sleipnir::detail {

inline constexpr std::size_t ECDSA_SIGNATURE_BYTES = AUTH_FRAME_SIZE; // 64: r || s

[[nodiscard]] inline bool cryptoBackendAvailable() noexcept
{
#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
    return true;
#else
    return false;
#endif
}

#ifdef GR_SLEIPNIR4_HAVE_OPENSSL

namespace crypto_detail {

struct EvpPkeyFree {
    void operator()(EVP_PKEY* p) const noexcept
    {
        if (p != nullptr) {
            EVP_PKEY_free(p);
        }
    }
};

struct BioFree {
    void operator()(BIO* p) const noexcept
    {
        if (p != nullptr) {
            BIO_free(p);
        }
    }
};

struct MdCtxFree {
    void operator()(EVP_MD_CTX* p) const noexcept
    {
        if (p != nullptr) {
            EVP_MD_CTX_free(p);
        }
    }
};

struct EcdsaSigFree {
    void operator()(ECDSA_SIG* p) const noexcept
    {
        if (p != nullptr) {
            ECDSA_SIG_free(p);
        }
    }
};

inline bool sha256Digest(std::span<const std::uint8_t> data, std::array<std::uint8_t, 32>& out) noexcept
{
    return SHA256(data.data(), data.size(), out.data()) != nullptr;
}

inline EVP_PKEY* loadPrivateKeyPem(std::string_view path) noexcept
{
    if (path.empty()) {
        return nullptr;
    }
    const std::string path_s(path);
    BIO*              bio = BIO_new_file(path_s.c_str(), "r");
    if (bio == nullptr) {
        return nullptr;
    }
    EVP_PKEY* pkey = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    return pkey;
}

inline EVP_PKEY* loadPublicKeyPem(std::string_view path) noexcept
{
    if (path.empty()) {
        return nullptr;
    }
    const std::string path_s(path);
    BIO*              bio = BIO_new_file(path_s.c_str(), "r");
    if (bio == nullptr) {
        return nullptr;
    }
    EVP_PKEY* pkey = PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    return pkey;
}

inline bool signatureDerToRaw(const unsigned char* der, int der_len, std::span<std::uint8_t> sig_out) noexcept
{
    if (der == nullptr || der_len <= 0 || sig_out.size() < ECDSA_SIGNATURE_BYTES) {
        return false;
    }
    const unsigned char* p   = der;
    ECDSA_SIG*           sig = d2i_ECDSA_SIG(nullptr, &p, der_len);
    if (sig == nullptr) {
        return false;
    }
    const BIGNUM* r = nullptr;
    const BIGNUM* s = nullptr;
    ECDSA_SIG_get0(sig, &r, &s);
    const bool ok = (r != nullptr) && (s != nullptr)
        && BN_bn2binpad(r, sig_out.data(), 32) == 32
        && BN_bn2binpad(s, sig_out.data() + 32, 32) == 32;
    ECDSA_SIG_free(sig);
    return ok;
}

inline bool signatureRawToDer(std::span<const std::uint8_t> sig_in, std::vector<unsigned char>& der_out) noexcept
{
    if (sig_in.size() < ECDSA_SIGNATURE_BYTES) {
        return false;
    }
    BIGNUM* r = BN_bin2bn(sig_in.data(), 32, nullptr);
    BIGNUM* s = BN_bin2bn(sig_in.data() + 32, 32, nullptr);
    if (r == nullptr || s == nullptr) {
        BN_free(r);
        BN_free(s);
        return false;
    }
    ECDSA_SIG* sig = ECDSA_SIG_new();
    if (sig == nullptr || ECDSA_SIG_set0(sig, r, s) != 1) {
        ECDSA_SIG_free(sig);
        BN_free(r);
        BN_free(s);
        return false;
    }
    const int len = i2d_ECDSA_SIG(sig, nullptr);
    if (len <= 0) {
        ECDSA_SIG_free(sig);
        return false;
    }
    der_out.assign(static_cast<std::size_t>(len), 0U);
    unsigned char* p = der_out.data();
    const int      n = i2d_ECDSA_SIG(sig, &p);
    ECDSA_SIG_free(sig);
    return n == len;
}

inline bool digestSign(EVP_PKEY* pkey, std::span<const std::uint8_t> digest, std::vector<unsigned char>& der_out) noexcept
{
    if (pkey == nullptr) {
        return false;
    }
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx == nullptr) {
        return false;
    }
    bool ok = EVP_DigestSignInit(ctx, nullptr, EVP_sha256(), nullptr, pkey) == 1;
    std::size_t der_len = 0UZ;
    if (ok) {
        ok = EVP_DigestSign(ctx, nullptr, &der_len, digest.data(), digest.size()) == 1;
    }
    if (ok) {
        der_out.assign(der_len, 0U);
        ok = EVP_DigestSign(ctx, der_out.data(), &der_len, digest.data(), digest.size()) == 1;
        if (ok) {
            der_out.resize(der_len);
        }
    }
    EVP_MD_CTX_free(ctx);
    return ok;
}

inline bool digestVerify(EVP_PKEY* pkey,
                         std::span<const std::uint8_t> digest,
                         std::span<const unsigned char> der) noexcept
{
    if (pkey == nullptr || der.empty()) {
        return false;
    }
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx == nullptr) {
        return false;
    }
    bool ok = EVP_DigestVerifyInit(ctx, nullptr, EVP_sha256(), nullptr, pkey) == 1;
    if (ok) {
        ok = EVP_DigestVerify(ctx, der.data(), der.size(), digest.data(), digest.size()) == 1;
    }
    EVP_MD_CTX_free(ctx);
    return ok;
}

} // namespace crypto_detail

#endif // GR_SLEIPNIR4_HAVE_OPENSSL

// Sign payload with the PEM private key. Writes 64-byte r||s on success.
inline bool generateEcdsaSignature(std::span<const std::uint8_t> data,
                                   std::string_view              private_key_path,
                                   std::span<std::uint8_t>       signature_out) noexcept
{
    if (signature_out.size() < ECDSA_SIGNATURE_BYTES) {
        return false;
    }
    std::fill(signature_out.begin(), signature_out.begin() + static_cast<std::ptrdiff_t>(ECDSA_SIGNATURE_BYTES),
              static_cast<std::uint8_t>(0));
#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
    try {
        EVP_PKEY* pkey = crypto_detail::loadPrivateKeyPem(private_key_path);
        if (pkey == nullptr) {
            return false;
        }
        std::array<std::uint8_t, 32> digest{};
        bool                         ok = crypto_detail::sha256Digest(data, digest);
        std::vector<unsigned char>   der;
        if (ok) {
            ok = crypto_detail::digestSign(pkey, std::span<const std::uint8_t>(digest), der);
        }
        if (ok) {
            ok = crypto_detail::signatureDerToRaw(der.data(), static_cast<int>(der.size()), signature_out);
        }
        EVP_PKEY_free(pkey);
        return ok;
    } catch (...) {
        return false;
    }
#else
    (void)data;
    (void)private_key_path;
    return false;
#endif
}

inline bool verifyEcdsaSignature(std::span<const std::uint8_t> data,
                                 std::span<const std::uint8_t> signature,
                                 std::string_view              public_key_path) noexcept
{
#ifdef GR_SLEIPNIR4_HAVE_OPENSSL
    try {
        if (signature.size() < ECDSA_SIGNATURE_BYTES) {
            return false;
        }
        EVP_PKEY* pkey = crypto_detail::loadPublicKeyPem(public_key_path);
        if (pkey == nullptr) {
            return false;
        }
        std::array<std::uint8_t, 32> digest{};
        bool                         ok = crypto_detail::sha256Digest(data, digest);
        std::vector<unsigned char>   der;
        if (ok) {
            ok = crypto_detail::signatureRawToDer(signature.first(ECDSA_SIGNATURE_BYTES), der);
        }
        if (ok) {
            ok = crypto_detail::digestVerify(pkey, std::span<const std::uint8_t>(digest), der);
        }
        EVP_PKEY_free(pkey);
        return ok;
    } catch (...) {
        return false;
    }
#else
    (void)data;
    (void)signature;
    (void)public_key_path;
    return false;
#endif
}

inline std::string trimCallsign(std::string_view callsign) noexcept
{
    std::size_t begin = 0UZ;
    std::size_t end   = callsign.size();
    while (begin < end && (callsign[begin] == ' ' || callsign[begin] == '\0')) {
        ++begin;
    }
    while (end > begin && (callsign[end - 1UZ] == ' ' || callsign[end - 1UZ] == '\0')) {
        --end;
    }
    return std::string(callsign.substr(begin, end - begin));
}

inline std::string publicKeyPathForCallsign(std::string_view store_path, std::string_view callsign) noexcept
{
    try {
        const std::string cs = trimCallsign(callsign);
        if (store_path.empty() || cs.empty()) {
            return {};
        }
        std::filesystem::path p{std::string(store_path)};
        p /= (cs + ".pem");
        return p.string();
    } catch (...) {
        return {};
    }
}

inline std::string extractCallsignMarker(std::span<const std::uint8_t> voice_frame) noexcept
{
    if (voice_frame.size() < 45UZ) {
        return {};
    }
    std::string cs(5UZ, ' ');
    for (std::size_t i = 0UZ; i < 5UZ; ++i) {
        cs[i] = static_cast<char>(voice_frame[40UZ + i]);
    }
    return trimCallsign(cs);
}

// Build the 64-byte auth frame (raw ECDSA r||s) over the assembled voice superframe.
inline std::array<std::uint8_t, AUTH_FRAME_SIZE>
buildAuthFrame(std::span<const std::uint8_t> superframe_voice_bytes,
               std::string_view              private_key_path) noexcept
{
    std::array<std::uint8_t, AUTH_FRAME_SIZE> sig{};
    (void)generateEcdsaSignature(superframe_voice_bytes, private_key_path, sig);
    return sig;
}

inline bool verifyAuthFrame(std::span<const std::uint8_t> auth_frame,
                            std::span<const std::uint8_t> superframe_voice_bytes,
                            std::string_view              public_key_store_path,
                            std::string_view              sender_callsign) noexcept
{
    if (auth_frame.size() < AUTH_FRAME_SIZE) {
        return false;
    }
    const std::string key_path = publicKeyPathForCallsign(public_key_store_path, sender_callsign);
    if (key_path.empty()) {
        return false;
    }
    return verifyEcdsaSignature(superframe_voice_bytes, auth_frame.first(AUTH_FRAME_SIZE), key_path);
}

} // namespace gnuradio4::sleipnir::detail

#endif
