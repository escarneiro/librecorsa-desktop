#include "net/checks.hpp"

#include <algorithm>
#include <cmath>

// Ported from the web version's src/lib/net/wire.ts (finite, clampStr, asColor, asPeerVehicle...)

namespace lcd::net {

const std::array<std::string_view, 6> kCompounds{"supersoft", "soft",         "medium",
                                                 "hard",      "intermediate", "wet"};
const std::array<std::string_view, 30> kVehicles{"lc26",
                                                 "lc25",
                                                 "f12026-car",
                                                 "amg-gt3",
                                                 "liana",
                                                 "mtr-496r",
                                                 "lc-lmdh",
                                                 "nissan-r33-jgtc",
                                                 "nissan-r32-jtcc",
                                                 "bmw-m1-procar",
                                                 "vw-scirocco-gtx",
                                                 "chaparral-2d",
                                                 "chaparral-2d-67",
                                                 "porsche-934-rsr",
                                                 "copa-montana",
                                                 "f1-2007",
                                                 "cat04",
                                                 "bmw-m6-gt3",
                                                 "mx5-gt4",
                                                 "aston-vantage-gte",
                                                 "porsche-911-rsr",
                                                 "ferrari-488-gte",
                                                 "nissan-gtr-gt1",
                                                 "lc-gt3",
                                                 "zonda-c12r",
                                                 "ligier-jsp4",
                                                 "audi-r8-hit",
                                                 "oreca-07",
                                                 "vanwall-680",
                                                 "ka100"};

const std::u16string* textAt(const js::Value& from, std::string_view key) {
    const js::Value* v = from.at(key);
    return v != nullptr && v->type == js::Value::Type::String ? &v->text : nullptr;
}

std::optional<double> numberAt(const js::Value& from, std::string_view key, double low, double high) {
    const js::Value* v = from.at(key);
    return v != nullptr && v->isFinite() && v->number >= low && v->number <= high ? std::optional(v->number)
                                                                                  : std::nullopt;
}
std::optional<int> countAt(const js::Value& from, std::string_view key) {
    const std::optional<double> v = numberAt(from, key, 0.0, kMostLaps);
    return v && std::floor(*v) == *v ? std::optional(static_cast<int>(*v)) : std::nullopt;
}

/// Without control characters and angle brackets, cut to so many characters (never within one)
std::string shown(std::u16string text, std::size_t most) {
    std::erase_if(text, [](char16_t c) { return c < 0x20 || c == 0x7f || c == u'<' || c == u'>'; });
    std::size_t end = 0;
    for (std::size_t n = 0; n < most && end < text.size(); n++) {
        const bool pair = text[end] >= 0xD800 && text[end] <= 0xDBFF && end + 1 < text.size() &&
                          text[end + 1] >= 0xDC00 && text[end + 1] <= 0xDFFF;
        end += pair ? 2 : 1;
    }
    return toUtf8(std::u16string_view(text).substr(0, end));
}

std::string colour(const std::u16string* text) {
    const auto hex = [](char16_t c) {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F');
    };
    if (text != nullptr && text->size() == 7 && text->front() == u'#' &&
        std::all_of(text->begin() + 1, text->end(), hex))
        return toUtf8(*text);
    return "#E10600";
}

std::optional<std::string> cutTextAt(const js::Value& from, std::string_view key, std::size_t most) {
    const std::u16string* text = textAt(from, key);
    return text != nullptr ? std::optional(toUtf8(std::u16string_view(*text).substr(0, most))) : std::nullopt;
}

bool trueAt(const js::Value& from, std::string_view key) {
    const js::Value* v = from.at(key);
    return v != nullptr && v->type == js::Value::Type::Bool && v->flag;
}

const js::Value* objectAt(const js::Value& from, std::string_view key) {
    const js::Value* v = from.at(key);
    return v != nullptr && (v->isRecord() || v->type == js::Value::Type::Array) ? v : nullptr;
}

const js::Value* listAt(const js::Value& from, std::string_view key) {
    const js::Value* v = from.at(key);
    return v != nullptr && v->type == js::Value::Type::Array ? v : nullptr;
}

std::optional<std::string> vehicleAt(const js::Value& from, std::string_view key) {
    const std::u16string* vehicle = textAt(from, key);
    // (The 2026 Prototype's first id)
    return vehicle != nullptr && *vehicle == u"vf26" ? std::optional<std::string>("lc26")
                                                     : oneOf(kVehicles, vehicle);
}

std::optional<std::string> liveryAt(const js::Value& from, std::string_view key) {
    const std::u16string* livery = textAt(from, key);
    // (A mod's is only on its owner's computer)
    return livery != nullptr && !livery->empty() && !livery->starts_with(u"mod:") ? cutTextAt(from, key, 32)
                                                                                  : std::nullopt;
}

} // namespace lcd::net
