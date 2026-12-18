#include "sim/auto_gearbox.hpp"

#include <optional>

namespace lcd {

namespace {

constexpr double kOwnShiftHolds = 1.0;
// Pedals: lifted off the throttle, on the brake, and braking for a corner
constexpr double kLifted = 0.02;
constexpr double kBraking = 0.05;
constexpr double kBrakingHard = 0.3;
/// Between two shifts down then (s)
constexpr double kBetweenDown = 0.25;
/// On the throttle, down no sooner after a shift up (s)
constexpr double kAfterUp = 1.0;
/// An engine on its limiter swings this far below it (rpm)
constexpr double kLimiterBand = 200.0;

/// Whether the driver's shift holds back one in `direction`. `needed` by the engine, it never does.
bool holds(OwnShift& own, int direction, const AutoShiftInput& car, bool needed) {
    if (own.direction != 0) {
        const bool ended =
            car.gear != own.gear ||
            (own.direction > 0 ? car.brake > kBraking || (own.left <= 0.0 && car.throttle < kLifted)
                               : own.left <= 0.0);
        if (ended)
            own = {};
    }
    if (needed || own.direction == 0 || direction == own.direction)
        return false;
    return direction < 0 || own.left > 0.0;
}

bool wantsUp(const AutoShiftInput& car, const GearboxData& gearbox) {
    return car.gear < car.topGear && car.engine >= gearbox.shiftUp && car.onGround &&
           (!car.spinning || car.road >= gearbox.shiftUp || gearbox.upWhileSpinning);
}

/// Whether the engine needs it, or nothing when there is no reason to
std::optional<bool> wantsDown(const AutoShiftInput& car, const GearboxData& gearbox) {
    if (car.gear <= 1)
        return std::nullopt;
    if (gearbox.shiftDownBraking && car.brake > kBrakingHard && car.sinceDown > kBetweenDown &&
        car.roadBelow < *gearbox.shiftDownBraking)
        return true;
    const bool braking = car.brake > kBraking;
    const bool labouring = car.road < labouringRpm(gearbox);
    if (!labouring && !(car.road < gearbox.shiftDown && (braking || car.sinceUp > kAfterUp)))
        return std::nullopt;
    if (car.roadBelow >= gearbox.shiftUp - kShiftMargin)
        return std::nullopt;
    return braking || labouring;
}

} // namespace

OwnShift ownShift(int direction, int gear) {
    return {.direction = direction, .gear = gear, .left = kOwnShiftHolds};
}

double labouringRpm(const GearboxData& gearbox) {
    return 0.65 * gearbox.shiftDown;
}

int autoShift(const AutoShiftInput& car, const GearboxData& gearbox, OwnShift& own) {
    if (car.gear < 1)
        return 0;
    if (wantsUp(car, gearbox))
        return holds(own, 1, car, car.engine >= gearbox.limiter - kLimiterBand) ? 0 : 1;
    const std::optional<bool> needed = wantsDown(car, gearbox);
    return !needed || holds(own, -1, car, *needed) ? 0 : -1;
}

} // namespace lcd
