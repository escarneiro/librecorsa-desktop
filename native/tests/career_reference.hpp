#pragma once

#include "core/js_text.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

/// What tools/career-reference.ts made
inline const nlohmann::json& careerReference() {
    static const nlohmann::json kRead = [] {
        const char* other = std::getenv("LCD_CAREER_REFERENCE");
        std::ifstream in(other != nullptr ? other : LCD_REPOSITORY "/native/tests/career_reference.json");
        return nlohmann::json::parse(in);
    }();
    return kRead;
}

/// The same text for the same value, whatever the order of its members
inline std::string sorted(const nlohmann::json& x) {
    std::string out;
    if (x.is_array()) {
        for (const auto& item : x)
            out += (out.empty() ? "" : ",") + sorted(item);
        return '[' + out + ']';
    }
    if (x.is_object()) {
        for (const auto& [name, value] : x.items())
            out += (out.empty() ? "" : ",") + nlohmann::json(name).dump() + ':' + sorted(value);
        return '{' + out + '}';
    }
    return x.is_number() ? lcd::js::text(x.get<double>()) : x.dump();
}

inline std::uint32_t hashOf(const nlohmann::json& x) {
    std::uint32_t out = 0x811c9dc5U;
    for (const char c : sorted(x))
        out = (out ^ static_cast<unsigned char>(c)) * 0x01000193U;
    return out;
}
