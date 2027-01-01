#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

// Shifting, by the driver and by the gearbox itself

namespace lcd {

namespace {

/// Slower, the car stands as far as the gearbox is concerned (m/s)
constexpr double kStanding = 2.0;
/// More slip is spinning wheels
constexpr double kSpinning = 0.14;

// Down a gear out of a corner for a computer driver: with this much throttle and no more brakes, for this much more
// power, not above this share of the speed to shift up at (rpm), and so long after shifting up and down (s)
constexpr double kKickdownThrottle = 0.6;
constexpr double kKickdownBrake = 0.05;
constexpr double kKickdownGain = 1.2;
constexpr double kKickdownShare = 0.8;
constexpr double kKickdownAfterUp = 1.5;
constexpr double kKickdownAfterDown = 0.5;

} // namespace

/// What the driver has just pulled or pressed; holding it does nothing more
void Vehicle::readShifts(const DriverInput& input) {
    if (input.shiftUp && !shiftsBefore_.up)
        pull(1);
    if (input.shiftDown && !shiftsBefore_.down)
        pull(-1);
    if (input.neutral && !shiftsBefore_.neutral)
        putInNeutral();
    if (input.select != 0 && input.select != shiftsBefore_.select) {
        state_.drive.waiting = 0;
        state_.drive.own = {};
        shiftTo(input.select);
    }
    if (input.flaps && !shiftsBefore_.flaps)
        state_.flaps.press();
    shiftsBefore_ = {input.shiftUp, input.shiftDown, input.neutral, input.select, input.flaps};
}

void Vehicle::shift(const DriverInput& input) {
    Drivetrain& drive = state_.drive;
    if (drive.waiting != 0 && drive.shifting <= 0.0) {
        const int direction = drive.waiting;
        drive.waiting = 0;
        pull(direction);
    }
    if (setup.automaticGearbox && drive.shifting <= 0.0)
        shiftByItself(input);
}

void Vehicle::pull(int direction) {
    Drivetrain& drive = state_.drive;
    if (drive.shifting > 0.0)
        drive.waiting = direction;
    else if (shiftTo(drive.gear + direction))
        drive.own = ownShift(direction, drive.gear);
}

void Vehicle::putInNeutral() {
    Drivetrain& drive = state_.drive;
    drive.waiting = 0;
    drive.own = {};
    if (drive.gear == 0)
        return;
    drive.gear = 0;
    drive.shifting = car_.gearbox.upTime;
}

/// False when the gearbox refuses
bool Vehicle::shiftTo(int gear) {
    const GearboxData& gearbox = car_.gearbox;
    Drivetrain& drive = state_.drive;
    findAxes();
    const double forward = dot(state_.velocity, axes_.forward);
    const auto turnsAt = [&](int in) { return roadRpm(in, std::abs(forward)); };
    const bool rollingInNeutral = drive.gear == 0 && forward > kStanding;
    if (rollingInNeutral)
        gear = gearForSpeed(forward);
    gear = std::clamp(gear, -1, static_cast<int>(gearbox.ratios.size()));
    const bool down = gear > 0 && gear < drive.gear;
    if (gear == drive.gear || (gear == 0 && drive.gear > 0 && speed() > kStanding) ||
        (gear < 0 && speed() > kStanding))
        return false;
    if (down && turnsAt(gear) > gearbox.limiter + (gearbox.down ? gearbox.down->overrun : -200.0))
        return false;

    if (gear > drive.gear)
        drive.sinceUp = 0.0;
    if (down)
        drive.sinceDown = 0.0;
    const bool held = drive.clutch > 0.5;
    if (gearbox.upCut.value_or(0.0) != 0.0 && !gearbox.upNeutral && drive.gear > 0 && gear > drive.gear &&
        held)
        drive.engineSpeed *= gearbox.ratios[static_cast<std::size_t>(gear) - 1] /
                             gearbox.ratios[static_cast<std::size_t>(drive.gear) - 1];
    drive.gear = gear;
    drive.gained = 0.0;
    drive.shifting = down ? gearbox.downTime : gearbox.upTime;
    // The engine meets the new gear's speed
    if (!drive.stall.stalled && (rollingInNeutral || (down && !gearbox.down && held)))
        drive.engineSpeed = js::max(drive.engineSpeed, js::min(turnsAt(gear), gearbox.limiter) * kFromRpm);
    return true;
}

void Vehicle::shiftByItself(const DriverInput& input) {
    Drivetrain& drive = state_.drive;
    const GearboxData& gearbox = car_.gearbox;
    if (drive.gear == 0 && input.throttle > 0.1) {
        shiftTo(1);
        return;
    }
    if (drive.gear < 1)
        return;
    findAxes();
    const double forward = std::abs(dot(state_.velocity, axes_.forward));
    const double road = roadRpm(drive.gear, forward);
    const int top = static_cast<int>(gearbox.ratios.size());
    const bool bySpin = gearbox.upWhileSpinning && drive.gear < top &&
                        roadRpm(drive.gear + 1, forward) >= labouringRpm(gearbox) + kShiftMargin;
    AutoShiftInput car{
        .gear = drive.gear,
        .topGear = top,
        .engine = drive.clutch >= 0.99
                      ? js::min(engineRpm(), bySpin ? std::numeric_limits<double>::infinity() : road * 1.3)
                      : road,
        .road = road,
        .roadBelow = roadRpm(drive.gear - 1, forward),
        .throttle = input.throttle,
        .brake = input.brake,
        .sinceUp = drive.sinceUp,
        .sinceDown = drive.sinceDown,
        .onGround = false,
    };
    double slip = -std::numeric_limits<double>::infinity();
    const auto watch = [&](const std::array<std::size_t, 2>& pair) {
        for (const std::size_t i : pair) {
            car.onGround = car.onGround || state_.wheels[i].load > 1.0;
            slip = js::max(slip, state_.wheels[i].slipRatio);
        }
    };
    watch(driven());
    if (car_.fourWheelDrive)
        watch(notDriven());
    car.spinning = slip > kSpinning;
    const int direction = autoShift(car, gearbox, drive.own);
    if (direction == 0) {
        if (kickdown && wantsKickdown(car))
            shiftTo(drive.gear - 1);
        return;
    }
    // Up while the wheels spin: not down again as soon as they grip
    const bool through = direction > 0 && car.spinning && road < gearbox.shiftUp;
    if (shiftTo(drive.gear + direction) && through)
        drive.own = ownShift(1, drive.gear);
}

/// Out of a corner the gearbox keeps the gear that the brakes left it in unless the engine labours. After light brakes
/// that is a gear too high.
bool Vehicle::wantsKickdown(const AutoShiftInput& car) const {
    if (car.gear < 2 || car.throttle < kKickdownThrottle || car.brake > kKickdownBrake || !car.onGround ||
        car.spinning || car.sinceUp < kKickdownAfterUp || car.sinceDown < kKickdownAfterDown ||
        car.roadBelow > kKickdownShare * car_.gearbox.shiftUp)
        return false;
    const auto powerIn = [&](int gear, double rpm) {
        return power_.at(rpm) * (torqueForGear_ ? torqueForGear_->at(gear) : 1.0);
    };
    return powerIn(car.gear - 1, car.roadBelow) >= kKickdownGain * powerIn(car.gear, car.road);
}

} // namespace lcd
