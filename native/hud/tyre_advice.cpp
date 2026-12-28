#include "hud/tyre_advice.hpp"

namespace lcd::hud {

namespace {

/// Asked for that long before it is said, or no longer said (ms)
constexpr double kHold = 6000.0;
// Water on the line past which these are the tyre (mm)
constexpr double kIntermediates = 0.2;
constexpr double kFullWets = 1.15;

} // namespace

std::optional<TyreKind> tyresAskedFor(double lineWater, TyreKind on) {
    const TyreKind best = lineWater > kFullWets        ? TyreKind::Wet
                          : lineWater > kIntermediates ? TyreKind::Intermediate
                                                       : TyreKind::Slick;
    return best == on ? std::nullopt : std::optional(best);
}

std::optional<TyreKind> TyreAdvice::update(double lineWater, CompoundSlot on, double nowMs) {
    const std::optional<TyreKind> asked = tyresAskedFor(lineWater, kindOf(on));
    if (on_ != on) {
        on_ = on;
        asked_ = asked;
        since_ = nowMs;
        shown_.reset();
    } else if (asked != asked_) {
        asked_ = asked;
        since_ = nowMs;
    } else if (asked != shown_ && nowMs - since_ >= kHold) {
        shown_ = asked;
    }
    return shown_;
}

} // namespace lcd::hud
