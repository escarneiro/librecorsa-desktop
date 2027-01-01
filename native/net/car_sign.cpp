#include "net/car_sign.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>

namespace lcd::net {

namespace {

constexpr std::string_view kHead = "car-";
constexpr std::string_view kDigits = "0123456789abcdef";
constexpr std::size_t kSign = 16;
/// More liveries than any car has
constexpr std::size_t kMostSkins = 9999;

} // namespace

std::string signOf(std::string_view id) {
    // FNV-1a
    std::uint64_t sum = 0xcbf29ce484222325U;
    for (const char c : id)
        sum = (sum ^ static_cast<unsigned char>(c)) * 0x100000001b3U;
    std::string out;
    for (int shift = 60; shift >= 0; shift -= 4)
        out += kDigits[sum >> shift & 15U];
    return out;
}

std::string liveryWord(const CarSign& sign) {
    return std::string(kHead) + sign.car + "-" + std::to_string(std::min(sign.skin, kMostSkins));
}

std::optional<CarSign> signIn(std::string_view livery) {
    if (!livery.starts_with(kHead) || livery.size() < kHead.size() + kSign + 2 ||
        livery[kHead.size() + kSign] != '-')
        return std::nullopt;
    CarSign out{.car = std::string(livery.substr(kHead.size(), kSign))};
    const std::string_view skin = livery.substr(kHead.size() + kSign + 1);
    const auto [end, problem] = std::from_chars(skin.data(), skin.data() + skin.size(), out.skin);
    if (problem != std::errc() || end != skin.data() + skin.size() || out.skin > kMostSkins ||
        out.car.find_first_not_of(kDigits) != std::string::npos)
        return std::nullopt;
    return out;
}

} // namespace lcd::net
