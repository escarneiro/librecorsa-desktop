#include "content/driver_name.hpp"

#include "content/js_json.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lcd {

namespace {

constexpr std::array<std::string_view, 16> kFirst{"Apex",  "Late",  "Slick", "Turbo", "Rapid", "Swift",
                                                  "Bold",  "Wild",  "Lucky", "Iron",  "Neon",  "Volt",
                                                  "Prime", "Sharp", "Clean", "Flat"};
constexpr std::array<std::string_view, 16> kSecond{"Falcon", "Comet", "Viper", "Arrow", "Lynx",  "Hornet",
                                                   "Raven",  "Mako",  "Puma",  "Bolt",  "Racer", "Pilot",
                                                   "Fox",    "Hawk",  "Orca",  "Wasp"};
constexpr std::size_t kLongest = 16;

/// What JavaScript's `trim` takes away
bool isBlank(char16_t c) {
    return (c >= 0x09 && c <= 0x0d) || c == u' ' || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f ||
           c == 0x3000 || c == 0xfeff;
}

} // namespace

std::string driverNameOf(std::string_view text) {
    std::u16string name = fromUtf8(text);
    std::erase_if(name, [](char16_t c) { return c < 0x20 || c == 0x7f || c == u'<' || c == u'>'; });
    while (!name.empty() && isBlank(name.back()))
        name.pop_back();
    name.erase(name.begin(), std::ranges::find_if_not(name, isBlank));
    // Whole characters, some of which are two of UTF-16
    std::size_t end = 0;
    for (std::size_t n = 0; n < kLongest && end < name.size(); n++)
        end += name[end] >= 0xd800 && name[end] < 0xdc00 && end + 1 < name.size() ? 2 : 1;
    name.resize(end);
    return name.empty() ? PlayerSettings{}.driverName : toUtf8(name);
}

void makeUpDriver(PlayerSettings& settings, const std::function<double()>& chance) {
    const auto pick = [&](const auto& words) {
        const auto at = static_cast<std::size_t>(std::floor(chance() * static_cast<double>(words.size())));
        return std::string(words[std::min(at, words.size() - 1)]);
    };
    const std::string animal = pick(kSecond);
    const std::string first = pick(kFirst);
    const int number = 100 + std::min(899, static_cast<int>(std::floor(chance() * 900.0)));
    settings.driverName = first + " " + animal + " " + std::to_string(number);
    if (settings.driverCode == PlayerSettings{}.driverCode)
        settings.driverCode = driverCodeOf(animal);
    settings.driverNameMadeUp = true;
}

void nameDriver(PlayerSettings& settings, std::string_view typed) {
    const bool blank =
        driverNameOf(typed) == PlayerSettings{}.driverName && std::ranges::all_of(fromUtf8(typed), isBlank);
    const std::string name = blank ? settings.driverName : driverNameOf(typed);
    if (settings.driverNameMadeUp && name != settings.driverName)
        settings.driverCode = driverCodeOf(name);
    settings.driverName = name;
    settings.driverNameMadeUp = false;
}

bool asksForName(const PlayerSettings& settings) {
    return settings.driverNameMadeUp && !settings.driverNameAsked;
}

} // namespace lcd
