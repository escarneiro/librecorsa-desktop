#pragma once

#include "content/js_json.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

/// Reading a value of somebody else's JSON: what isn't as it should be is as if it weren't there
namespace lcd::net {

inline constexpr int kMostLaps = 99;

template <class Range, class T, class Part = std::identity>
bool holds(const Range& all, const T& one, Part part = {}) {
    return std::ranges::find(all, one, part) != std::ranges::end(all);
}

/// The web's tyre compounds and car models
extern const std::array<std::string_view, 6> kCompounds;
extern const std::array<std::string_view, 30> kVehicles;

const std::u16string* textAt(const js::Value& from, std::string_view key);
/// Cut to so many UTF-16 units
std::optional<std::string> cutTextAt(const js::Value& from, std::string_view key, std::size_t most);
std::optional<double> numberAt(const js::Value& from, std::string_view key, double low, double high);
/// Whole, from 0 to 99
std::optional<int> countAt(const js::Value& from, std::string_view key);
bool trueAt(const js::Value& from, std::string_view key);
/// An object, or a list, which JavaScript takes for one with nothing we ask for
const js::Value* objectAt(const js::Value& from, std::string_view key);
const js::Value* listAt(const js::Value& from, std::string_view key);

/// Without control characters and angle brackets, cut to so many characters (never within one)
std::string shown(std::u16string text, std::size_t most);
/// "#" and six hexadecimal digits, or the web's red
std::string colour(const std::u16string* text);
/// One of `kVehicles`, an old name brought up to date
std::optional<std::string> vehicleAt(const js::Value& from, std::string_view key);
/// A livery the others may have too: not a mod's
std::optional<std::string> liveryAt(const js::Value& from, std::string_view key);

template <std::size_t N>
std::optional<std::string> oneOf(const std::array<std::string_view, N>& known, const std::u16string* text) {
    if (text != nullptr)
        for (const std::string_view one : known)
            if (js::sameText(*text, one))
                return std::string(one);
    return std::nullopt;
}

} // namespace lcd::net
