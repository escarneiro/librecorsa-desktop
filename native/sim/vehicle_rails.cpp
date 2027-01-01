#include "core/jsmath.hpp"
#include "sim/tyre_pressure.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>

// A car that is moved along its line instead of driven: as much of it as the fuel it burns there depends on (the
// web's `driveTrackRail`)

namespace lcd {

namespace {

/// Steeper roads count as this (rad)
constexpr double kSteepest = 0.6;
/// A tyre pressed in by more than this isn't believed (m)
constexpr double kMostPressed = 0.045;
/// Of its side force, what a cornering tyre holds back
constexpr double kScrub = 0.06;
/// Of the limiter's speed: from here on the engine is on it in top gear
constexpr double kOnLimiter = 0.97;
/// Of its most power, what an engine gives at no speed at all
constexpr double kLeastPower = 0.35;

double mean(const Strips& of) {
    return (of[0] + of[1] + of[2]) / 3.0;
}

} // namespace

double Vehicle::limiterOnRails() const {
    return js::max(car_.engine.idle + 500.0, car_.gearbox.limiter);
}

void Vehicle::rideOnRails(const RailStep& to, double time) {
    const double v = js::max(0.0, to.speed);
    const double before = speed();
    const double slope = clamp(to.slope, -kSteepest, kSteepest);
    const double level = js::cos(slope);
    state_.velocity = {js::sin(to.heading) * v * level, v * js::sin(slope), js::cos(to.heading) * v * level};

    const double pressure = 0.5 * surroundings.airDensity * v * v;
    double lift = 0.0;
    double frontLift = 0.0;
    double drag = 0.0;
    for (std::size_t i = 0; i < wings_.size(); i++) {
        const WingData& data = car_.aero.wings[i];
        const double own = wings_[i].lift.at(data.angle) * data.area;
        lift += own;
        if (data.forwards > 0.0)
            frontLift += own;
        drag += wings_[i].drag.at(data.angle) * data.area;
    }
    const double down = js::max(0.0, pressure * lift);
    const double frontDown = js::max(0.0, pressure * frontLift);
    state_.air.drag = js::max(0.0, pressure * drag);

    // The tyres warm up with the work that the bends and the pedals make, and so roll on more pressure. (The web
    // warms their surface too, which nothing here reads.)
    const double gaining = time > 1e-5 ? (v - before) / time : 0.0;
    const double work =
        clamp(js::hypot(gaining, std::abs(v * to.turning)) / js::max(12.0, kGravity * 3.0), 0.0, 1.2);
    const double part = js::min(1.0, time / 16.0);
    for (VehicleWheel& wheel : state_.wheels) {
        const Tyre& t = tyre(wheel);
        wheel.load =
            restingLoad(wheel.front) + (wheel.front ? 0.5 * frontDown : 0.5 * js::max(0.0, down - frontDown));
        const double pressed = clamp(wheel.load / js::max(1e4, tyreRate(wheel)), 0.0, kMostPressed);
        wheel.rollingRadius = js::max(kLeastRadius, t.data.size.radius - pressed / 3.0);
        wheel.spin = v / wheel.rollingRadius;

        const auto [low, high] = t.peakTemperatures;
        const double inside =
            clamp(0.5 * (low + high) - 4.0 + 10.0 * work, surroundings.road, high + 10.0);
        TyreHeat& heat = wheel.heat;
        for (double& strip : heat.bulk)
            strip += (inside - strip) * part;
        heat.core = mean(heat.bulk);
        heat.gas += (heat.core - 6.0 - heat.gas) * part;
        wheel.pressure = hotPressure(wheel.coldPressure, t.data.pressure.coldTemperature, heat.gas,
                                     t.data.heat.rim.stretch);
    }

    state_.drive.gear = gearForSpeed(js::max(1.0, v));
    const double idle = car_.engine.idle * kFromRpm;
    state_.drive.engineSpeed =
        clamp(js::max(idle, drivenSpin() * ratio()), idle, limiterOnRails() * kFromRpm);
}

double Vehicle::powerOnRails(double throttle) const {
    const double limiter = js::max(car_.engine.idle + 500.0, car_.gearbox.limiter);
    return clamp(throttle, 0.0, 1.0) * peakPower_ * (0.35 + 0.65 * clamp(engineRpm() / limiter, 0.0, 1.0));
}

double Vehicle::shareOnRails(double speed, double gaining, double sideways, double slope) const {
    if (speed < 0.5)
        return 0.0;
    const double limiter = limiterOnRails();
    if (state_.drive.gear >= static_cast<int>(car_.gearbox.ratios.size()) &&
        engineRpm() >= kOnLimiter * limiter)
        return 1.0;
    const TyreForceData& force = tyres_[1].data.force;
    const double rolling =
        (force.rollingResistance + force.rollingSpeedGain * speed * speed) * mass_ * kGravity;
    const double scrub = kScrub * mass_ * std::abs(sideways);
    const double needed =
        (state_.air.drag + rolling + scrub + mass_ * kGravity * slope + mass_ * gaining) * speed;
    double most = 1.0;
    for (const auto& point : car_.engine.power)
        most = js::max(most, point.y);
    const double given =
        most * 1000.0 * (kLeastPower + (1.0 - kLeastPower) * clamp(engineRpm() / limiter, 0.0, 1.0));
    return given > 0.0 ? clamp(needed / given, 0.0, 1.0) : 0.0;
}

} // namespace lcd
