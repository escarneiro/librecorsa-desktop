#pragma once

#include "content/content_catalogue.hpp"

#include <doctest/doctest.h>
#include <openssl/evp.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace lcd::test {

/// A key pair of the test's own, and its signatures
struct Signer {
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key{nullptr, &EVP_PKEY_free};
    lcd::PublicKey publicKey{};

    Signer() {
        const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(
            EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr), &EVP_PKEY_CTX_free);
        EVP_PKEY* made = nullptr;
        REQUIRE(EVP_PKEY_keygen_init(ctx.get()) == 1);
        REQUIRE(EVP_PKEY_keygen(ctx.get(), &made) == 1);
        key.reset(made);
        std::size_t length = publicKey.size();
        REQUIRE(EVP_PKEY_get_raw_public_key(key.get(), publicKey.data(), &length) == 1);
    }

    std::vector<std::byte> sign(const std::string& text) const {
        const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
        REQUIRE(EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, key.get()) == 1);
        std::vector<std::byte> out(64);
        std::size_t length = out.size();
        REQUIRE(EVP_DigestSign(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &length,
                               reinterpret_cast<const unsigned char*>(text.data()), text.size()) == 1);
        REQUIRE(length == 64);
        return out;
    }
};

} // namespace lcd::test
