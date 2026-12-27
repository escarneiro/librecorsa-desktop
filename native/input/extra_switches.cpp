#include "input/extra_switches.hpp"

#include <cmath>

namespace lcd {

namespace {

constexpr double kOpensToKmh = 3.0;
constexpr double kShutsFromKmh = 8.0;

} // namespace

std::optional<bool> ExtraSwitches::press(std::size_t which, double speedKmh) {
    if (which >= there_.size() || !there_[which])
        return std::nullopt;
    if (!on_[which] && opens_[which] && !(std::abs(speedKmh) <= kOpensToKmh))
        return std::nullopt;
    on_[which] = !on_[which];
    return on_[which];
}

void ExtraSwitches::move(double speedKmh) {
    if (std::abs(speedKmh) > kShutsFromKmh)
        shut();
}

void ExtraSwitches::shut() {
    for (std::size_t i = 0; i < on_.size(); i++)
        if (opens_[i])
            on_[i] = false;
}

} // namespace lcd
