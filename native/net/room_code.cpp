#include "net/room_code.hpp"

#include "content/js_json.hpp"

#include <unicode/locid.h>
#include <unicode/normalizer2.h>
#include <unicode/unistr.h>

#include <algorithm>
#include <bit>
#include <vector>

// Ported from the web version's src/lib/net/room-key.ts, src/lib/net/online-config.ts (parseSocketBase) and
// src/lib/sim/multiplayer-sync.ts (generateRoomCode). SHA-256 after FIPS 180-4

namespace lcd::net {

namespace {

constexpr std::size_t kLongestCode = 6;
constexpr std::size_t kLongestPassword = 64;
constexpr std::string_view kBase64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr std::array<std::uint32_t, 64> kRounds{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

bool isCodeSign(char16_t c) {
    return (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9');
}

} // namespace

std::string roomCode(std::string_view typed) {
    const std::u16string trimmedText = trimmed(fromUtf8(typed));
    icu::UnicodeString text(trimmedText.data(), static_cast<int32_t>(trimmedText.size()));
    text.toUpper(icu::Locale::getRoot());
    std::u16string code(text.getBuffer(), static_cast<std::size_t>(text.length()));
    for (const std::u16string_view invite : {u"RWA-", u"LC-"})
        if (code.starts_with(invite)) {
            code.erase(0, invite.size());
            break;
        }
    std::string out;
    for (const char16_t c : code)
        if (isCodeSign(c) && out.size() < kLongestCode)
            out += static_cast<char>(c);
    return out;
}

bool isRoomCode(std::string_view code) {
    return code.size() >= 3 && code.size() <= kLongestCode &&
           std::ranges::all_of(code, [](char c) { return isCodeSign(static_cast<unsigned char>(c)); });
}

std::string newRoomCode(const std::function<double()>& chance) {
    static constexpr std::string_view kSigns = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    std::string code;
    while (code.size() < kLongestCode)
        code += kSigns[std::min(kSigns.size() - 1,
                                static_cast<std::size_t>(chance() * static_cast<double>(kSigns.size())))];
    return code;
}

std::array<std::uint8_t, 32> sha256(std::string_view text) {
    std::array<std::uint32_t, 8> hash{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::vector<std::uint8_t> bytes(text.begin(), text.end());
    const std::uint64_t bits = std::uint64_t{bytes.size()} * 8U;
    bytes.push_back(0x80);
    while (bytes.size() % 64 != 56)
        bytes.push_back(0);
    for (int shift = 56; shift >= 0; shift -= 8)
        bytes.push_back(static_cast<std::uint8_t>(bits >> static_cast<unsigned>(shift)));
    for (std::size_t block = 0; block < bytes.size(); block += 64) {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 16; i++)
            for (std::size_t k = 0; k < 4; k++)
                w[i] = (w[i] << 8U) | bytes[block + 4 * i + k];
        for (std::size_t i = 16; i < 64; i++) {
            const std::uint32_t a = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3U);
            const std::uint32_t b = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10U);
            w[i] = w[i - 16] + a + w[i - 7] + b;
        }
        std::array<std::uint32_t, 8> h = hash;
        for (std::size_t i = 0; i < 64; i++) {
            const std::uint32_t s1 = std::rotr(h[4], 6) ^ std::rotr(h[4], 11) ^ std::rotr(h[4], 25);
            const std::uint32_t t1 = h[7] + s1 + ((h[4] & h[5]) ^ (~h[4] & h[6])) + kRounds[i] + w[i];
            const std::uint32_t s0 = std::rotr(h[0], 2) ^ std::rotr(h[0], 13) ^ std::rotr(h[0], 22);
            const std::uint32_t t2 = s0 + ((h[0] & h[1]) ^ (h[0] & h[2]) ^ (h[1] & h[2]));
            h = {t1 + t2, h[0], h[1], h[2], h[3] + t1, h[4], h[5], h[6]};
        }
        for (std::size_t i = 0; i < 8; i++)
            hash[i] += h[i];
    }
    std::array<std::uint8_t, 32> out{};
    for (std::size_t i = 0; i < 32; i++)
        out[i] = static_cast<std::uint8_t>(hash[i / 4] >> (24U - 8U * (i % 4)));
    return out;
}

std::optional<std::string> roomKey(std::string_view code, std::string_view password) {
    UErrorCode status = U_ZERO_ERROR;
    const icu::Normalizer2* nfc = icu::Normalizer2::getNFCInstance(status);
    if (U_FAILURE(status))
        return std::nullopt;
    const icu::UnicodeString whole =
        nfc->normalize(icu::UnicodeString::fromUTF8(
                           icu::StringPiece(password.data(), static_cast<int32_t>(password.size()))),
                       status);
    if (U_FAILURE(status) || whole.isEmpty())
        return std::nullopt;
    std::string used;
    whole.tempSubString(0, whole.moveIndex32(0, static_cast<int32_t>(kLongestPassword))).toUTF8String(used);
    static constexpr std::string_view kHex = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t byte : sha256("librecorsa-room:" + roomCode(code) + ":" + used)) {
        out += kHex[byte >> 4U];
        out += kHex[byte & 15U];
    }
    return out;
}

std::string base64(std::string_view bytes) {
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        std::uint32_t three = 0;
        for (std::size_t k = 0; k < 3; k++)
            three = (three << 8U) | (i + k < bytes.size() ? static_cast<unsigned char>(bytes[i + k]) : 0U);
        for (std::size_t k = 0; k < 4; k++)
            out += i + k <= bytes.size() ? kBase64[(three >> (18U - 6U * k)) & 63U] : '=';
    }
    return out;
}

std::optional<std::string> fromBase64(std::string_view text) {
    std::string signs;
    for (const char c : text)
        // (A message may have broken it over lines)
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
            signs += c;
    if (signs.size() % 4 == 0)
        for (int k = 0; k < 2 && signs.ends_with('='); k++)
            signs.pop_back();
    if (signs.size() % 4 == 1)
        return std::nullopt;
    std::string out;
    std::uint32_t held = 0;
    unsigned bits = 0;
    for (const char c : signs) {
        const std::size_t value = kBase64.find(c);
        if (value == std::string_view::npos)
            return std::nullopt;
        held = (held << 6U) | static_cast<std::uint32_t>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((held >> bits) & 0xffU);
        }
    }
    return out;
}

std::string socketBase(std::string_view address) {
    std::string out = toUtf8(trimmed(fromUtf8(address)));
    while (out.ends_with('/'))
        out.pop_back();
    if (out.starts_with("http"))
        out.replace(0, 4, "ws");
    for (const std::string_view start : {"ws://", "wss://"})
        if (out.starts_with(start) && out.size() > start.size() && out[start.size()] != '/')
            return out;
    return {};
}

} // namespace lcd::net
