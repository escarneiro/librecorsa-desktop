#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

/// Made-up models are kept in the references as base64
inline std::vector<std::byte> decoded(const std::string& base64) {
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<std::byte> out;
    unsigned bits = 0;
    int have = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        bits = bits << 6 | static_cast<unsigned>(kDigits.find(c));
        if ((have += 6) >= 8)
            out.push_back(static_cast<std::byte>(bits >> (have -= 8) & 0xFF));
    }
    return out;
}
