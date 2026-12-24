#include "input/headlight_switch.hpp"

#include <utility>

namespace lcd {

namespace {

constexpr double kHoldMs = 500.0;
constexpr double kLeastFlashMs = 160.0;
constexpr double kLowSun = 6.0;
constexpr double kSomeRain = 0.25;

} // namespace

HeadlightButton::Step HeadlightButton::update(bool held, double nowMs, bool active) {
    const bool pressed = !std::exchange(before_, held) && held;
    if (!active || !held) {
        sinceMs_.reset();
        return {};
    }
    if (pressed)
        sinceMs_ = nowMs;
    if (!sinceMs_)
        return {};
    if (nowMs - *sinceMs_ < kHoldMs)
        return {.flash = true, .switches = false};
    sinceMs_.reset();
    return {.flash = false, .switches = true};
}

bool FlashTimer::update(bool wanted, double nowMs, bool active) {
    const bool now = active && wanted;
    if (now && !wanted_)
        sinceMs_ = nowMs;
    wanted_ = now;
    return now || (active && sinceMs_ && nowMs - *sinceMs_ < kLeastFlashMs);
}

bool HeadlightSwitch::on(double sunElevation, double rain) const {
    return chosen_.value_or(sunElevation < kLowSun || rain > kSomeRain);
}

} // namespace lcd
