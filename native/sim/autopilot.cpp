#include "sim/autopilot.hpp"

#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

// Back to the line: for each metre from it, for each m/s away, and at most (m/s²)
constexpr double kLinePull = 2.25;
constexpr double kLineDamping = 2.1;
constexpr double kMostLinePull = 3.0;

/// Of the pedals for each m/s too slow or fast
constexpr double kPedalForSpeed = 0.5;
/// How far ahead it aims on a dry road and on a wet one, for what the brakes take to bite (s)
constexpr double kLead = 0.05;
constexpr double kLeadWet = 0.2;
/// It counts as wet from here on
constexpr double kWet = 0.15;
/// How the planned speed changes is read over this much of the way (m)
constexpr double kSlopeOver = 6.0;
/// Nothing is learnt of corners on a wetter road than this
constexpr double kDryEnough = 0.05;
/// Past the edge of the road by more than this it has left it (m)
constexpr double kPastRoad = 0.3;

// It lifts when the rear tyres slide past this share of their peak, and more in the wet
constexpr double kSlide = 0.9;
constexpr double kSlideWet = 0.22;
constexpr double kLiftForSlide = 4.0;

/// Engines whose clutch closes below this (rpm) are held at their speed with the clutch pedal to start off
constexpr double kLazyClutch = 4000.0;

double flatLength(const Vector3& v) {
    return orElse(js::hypot(v.x, v.z), 1.0);
}

} // namespace

double frontPeakSlip(const Vehicle& vehicle) {
    const VehicleWheel& left = vehicle.state().wheels[0];
    const VehicleWheel& right = vehicle.state().wheels[1];
    const double load = left.load + right.load;
    return load > 0.0 && left.peakSlipAngle > 0.0 && right.peakSlipAngle > 0.0
               ? (left.load * left.peakSlipAngle + right.load * right.peakSlipAngle) / load
               : vehicle.tyre(true).data.force.peakSlipAngle * kRadians;
}

namespace {

/// What standing water leaves of the grip to plan with
double wetShare(const Vehicle& vehicle, double speed) {
    if (!(vehicle.surroundings.water > 0.0))
        return 1.0;
    const WetTraits traits = vehicle.tyre(true).data.wet.value_or(WetTraits{});
    return clamp(wetGrip(traits, vehicle.surroundings.water, js::max(30.0, speed), vehicle.realism.wet, 0.0) *
                     traits.dryGrip,
                 0.35, 1.0);
}

} // namespace

Autopilot::Autopilot(const CarData& car, const Track& track, const AutopilotEdges* edges)
    : track_(track), line_(car, track, edges),
      toFront_(car.chassis.wheelbase * (1.0 - car.chassis.frontWeight)),
      toRear_(car.chassis.wheelbase * car.chassis.frontWeight) {
    if (line_.measured())
        learning_.emplace(line_.cornered(), line_.speeds(), track.length(), line_.gain() != 1.0);
}

void Autopilot::reset() {
    letGo();
    launching_ = false;
    engaged_ = 0.0;
    gripping_ = false;
    if (learning_)
        learning_->placed();
}

void Autopilot::letGo() {
    pedal_ = 0.0;
    throttle_ = 0.0;
    turning_ = 0.0;
}

/// How sharply to turn now (1/m), positive to the left: to a point of the line ahead, and back to the line
double Autopilot::bendTo(const Vehicle& vehicle, const Seen& seen) const {
    const VehicleState& car = vehicle.state();
    const TrackSample ahead =
        track_.sampleAt(std::fmod(seen.on.s + js::max(10.0, seen.speed * 0.55), track_.length()));
    const double offset = line_.at(ahead);
    const double x = ahead.position.x + ahead.binormal.x * offset - car.position.x;
    const double z = ahead.position.z + ahead.binormal.z * offset - car.position.z;
    const double angle =
        js::atan2(x * seen.left.x + z * seen.left.z, x * seen.forward.x + z * seen.forward.z);
    const double bend = (2.0 * js::sin(angle)) / js::max(5.0, js::hypot(x, z));

    const Vector3& right = seen.on.sample.binormal;
    const double size = flatLength(right);
    const double toLeft = (right.x * seen.left.x + right.z * seen.left.z) / size;
    const double away = (line_.at(seen.on.sample) - seen.on.lateral) * toLeft;
    const double drifting = -((car.velocity.x * right.x + car.velocity.z * right.z) / size) * toLeft;
    const double pull = clamp(kLinePull * away + kLineDamping * drifting, -kMostLinePull, kMostLinePull);
    return bend + pull / js::max(100.0, seen.speed * seen.speed);
}

Autopilot::Steering Autopilot::steer(const Vehicle& vehicle, const Seen& seen) {
    const VehicleState& car = vehicle.state();
    const VehicleWheel& left = car.wheels[0];
    const VehicleWheel& right = car.wheels[1];
    const double speed = seen.speed;
    const double wheelbase = vehicle.car().chassis.wheelbase;
    const double bend = bendTo(vehicle, seen);
    const double turnError = speed * bend - car.turning.y;
    const double angleForTurn = wheelbase / js::max(10.0, speed);
    const double gain = 0.5 + 3.0 * clamp((speed - 65.0) / 30.0, 0.0, 1.0);

    // Braking takes from what the front tyres have for turning
    const double brakingPeak = js::max(0.02, 0.5 * (left.peakBraking + right.peakBraking));
    const double braking =
        (0.5 * (js::max(0.0, -left.slipRatio) + js::max(0.0, -right.slipRatio))) / brakingPeak;
    const double peak = frontPeakSlip(vehicle) * std::sqrt(js::max(0.2, 1.15 * 1.15 - braking * braking));
    const double forwards = js::max(1.0, dot(car.velocity, seen.forward));
    const double sideways = dot(car.velocity, seen.left);
    const double sliding = js::atan2(sideways, forwards);
    const double turning = -dot(car.turning, rotated({0.0, 1.0, 0.0}, car.orientation));
    const double slidingInFront = js::atan2(sideways - turning * toFront_, forwards);

    const double stiffness = left.corneringStiffness + right.corneringStiffness;
    const std::optional<double>& known = vehicle.car().autopilot.understeer;
    const double understeer =
        known ? *known * speed * speed * bend
        : stiffness > 0.0
            ? clamp((vehicle.mass() * speed * speed * bend * toRear_) / (wheelbase * stiffness), -peak, peak)
            : 0.0;
    const double slideGain = 0.8 + 0.45 * seen.wet;
    const double wanted = js::atan(wheelbase * bend) + understeer + slideGain * sliding +
                          gain * angleForTurn * turnError + turning_;
    const double angle = clamp(wanted, slidingInFront - peak, slidingInFront + peak);
    const bool atLimit = angle != wanted;
    if (!atLimit)
        turning_ = clamp(turning_ + turnError * angleForTurn * 2.0 * kVehicleStep, -0.05, 0.05);
    return {.angle = angle, .peak = peak, .atLimit = atLimit, .sliding = sliding, .turning = turning};
}

/// How fast to go at a place, at its pace (m/s)
double Autopilot::limitAt(double s, double wet) const {
    const double limit =
        line_.measured() ? line_.speedAt(s) : js::min(track_.brakingLimitAt(s) / 3.6, line_.speedAt(s));
    // What corners are planned with over the measured grip is for a dry road only
    const double forWet = line_.measured() ? js::pow(line_.gain(), -0.5 * clamp(wet / kWet, 0.0, 1.0)) : 1.0;
    return limit * pace * forWet;
}

/// The fastest from which the car can brake for all that comes
Autopilot::Speed Autopilot::wantedSpeed(const Vehicle& vehicle, const Seen& seen) const {
    const double speed = seen.speed;
    const double wet = wetShare(vehicle, speed);
    const double lead = js::max(4.0, speed * (seen.wet > kWet ? kLeadWet : kLead));
    double wanted = std::numeric_limits<double>::infinity();
    /// The place that sets it: how far on, and the braking for it (m/s²)
    std::optional<int> setBy;
    double brakingFor = 0.0;
    for (int ahead = 0; ahead <= 300; ahead += 5) {
        const double distance = ahead;
        const double then = limitAt(std::fmod(seen.on.s + lead + distance, track_.length()), seen.wet);
        if (then >= wanted)
            continue;
        const double braking = line_.braking(then, wet);
        const double now = js::min(speed, std::sqrt(then * then + 2.0 * braking * distance));
        const double mean = 0.5 * (braking + line_.braking(now, wet));
        const double here = std::sqrt(then * then + 2.0 * mean * distance);
        if (here < wanted) {
            wanted = here;
            setBy = ahead;
            brakingFor = mean;
        }
    }
    Speed out;
    if (setBy) {
        // At once with the need for it, and not only once the car is too fast. Where the plan itself sets the
        // speed it is the plan's slope, which eases off as the corner tightens.
        double gaining = -brakingFor;
        if (*setBy == 0) {
            const double then = limitAt(std::fmod(seen.on.s + lead + kSlopeOver, track_.length()), seen.wet);
            gaining = (then * then - wanted * wanted) / (2.0 * kSlopeOver);
        }
        if (gaining < 0.0)
            out.pedal = clamp(gaining / js::max(1.0, line_.fullBraking(speed, wet)), -1.0, 0.0);
    }
    const double away = std::abs(line_.at(seen.on.sample) - seen.on.lateral);
    out.wanted = wanted * (1.0 - 0.04 * js::min(5.0, js::max(0.0, away - 1.0)));
    return out;
}

/// Watches the corner that the car is in, and plans the lap again after one that taught something
void Autopilot::learn(const Vehicle& vehicle, const Seen& seen, const Steering& steering, bool offTrack) {
    if (!learning_)
        return;
    const auto& wheels = vehicle.state().wheels;
    const auto used = [&](std::size_t first) {
        const VehicleWheel& left = wheels[first];
        const VehicleWheel& right = wheels[first + 1];
        return (left.gripUsed * left.load + right.gripUsed * right.load) /
               js::max(1.0, left.load + right.load);
    };
    const TrackSample& sample = seen.on.sample;
    const bool learnt =
        learning_->observe({.s = seen.on.s,
                            .speed = seen.speed,
                            .limit = limitAt(seen.on.s, seen.wet),
                            .planned = line_.speedAt(seen.on.s),
                            .away = std::abs(line_.at(sample) - seen.on.lateral),
                            .slide = steering.sliding,
                            .off = offTrack || std::abs(seen.on.lateral) - sample.width / 2.0 > kPastRoad,
                            .disturbed = vehicle.surroundings.wetness > kDryEnough,
                            .use = js::max(used(0), used(2)),
                            .turning = std::abs(seen.speed * steering.turning),
                            .step = kVehicleStep});
    if (learnt)
        line_.plan(learning_->shares());
}

/// How far to hold the clutch pedal while starting off
double Autopilot::launchClutch(const Vehicle& vehicle, const DriverAids& aids, const Seen& seen,
                               double throttle, double pedal) {
    const CarData& car = vehicle.car();
    const Drivetrain& drive = vehicle.state().drive;
    const bool byPedal = !car.clutch.launch && car.clutch.closes < kLazyClutch;
    if (!launching_ || !byPedal || drive.gear != 1 || !(throttle > 0.25) || !(pedal > 0.0))
        return 0.0;
    const double idle = car.engine.idle;
    const double limiter = car.gearbox.limiter;
    const double share = 0.62 - 0.28 * seen.wet;
    const double wanted =
        js::min(limiter * 0.82, js::max(car.clutch.closes + 600.0, idle + share * (limiter - idle)));

    const std::size_t first = car.frontWheelDrive ? 0 : 2;
    const auto& wheels = vehicle.state().wheels;
    const double axle = 0.5 * (wheels[first].spin + wheels[first + 1].spin);
    const double ratio = car.gearbox.ratios[0] * car.gearbox.finalDrive;
    const double fromWheels = js::max(0.0, axle * ratio * kToRpm);
    if (aids.traction() < 0.95)
        gripping_ = true;
    if (!(fromWheels < wanted * 0.92) || gripping_) {
        engaged_ = 1.0;
        return 0.0;
    }
    const double to = clamp((vehicle.engineRpm() - wanted * 0.78) / js::max(400.0, wanted * 0.2), 0.12, 1.0);
    engaged_ += (to - engaged_) * js::min(1.0, kVehicleStep / 0.025);
    return clamp(1.0 - engaged_, 0.0, 1.0);
}

DriverInput Autopilot::drive(const Vehicle& vehicle, std::optional<double> near, DriverAids& aids,
                             double along, double sideways, bool offTrack) {
    const VehicleState& car = vehicle.state();
    const Seen seen{.left = rotated({1.0, 0.0, 0.0}, car.orientation),
                    .forward = rotated({0.0, 0.0, 1.0}, car.orientation),
                    .speed = vehicle.speed(),
                    .wet = clamp(vehicle.surroundings.wetness, 0.0, 1.0),
                    .on = track_.project(car.position.x, car.position.z, near)};
    const double speed = seen.speed;
    const double wet = seen.wet;
    const Steering steering = steer(vehicle, seen);

    const Speed target = wantedSpeed(vehicle, seen);
    learn(vehicle, seen, steering, offTrack);
    const double error = target.wanted - speed;
    if (pedal_ != 0.0 && error != 0.0 && js::sign(error) != js::sign(pedal_))
        pedal_ *= js::exp(-kVehicleStep * 14.0);
    const double quick = kPedalForSpeed * error;
    const bool full = std::abs(pedal_ + quick) >= 1.0 && js::sign(error) == js::sign(pedal_ + quick);
    if (!full)
        pedal_ = clamp(pedal_ + error * 0.01 * (kVehicleStep * 120.0), -1.0, 1.0);
    const double pedal = clamp(pedal_ + quick + target.pedal, -1.0, 1.0);

    const double slide =
        js::max(std::abs(car.wheels[2].slipAngle), std::abs(car.wheels[3].slipAngle)) / steering.peak;
    const double lift = clamp(1.0 - kLiftForSlide * (slide - (kSlide - kSlideWet * wet)), 0.15, 1.0);

    if (speed < 1.0) {
        if (!launching_) {
            engaged_ = 0.0;
            gripping_ = false;
        }
        launching_ = true;
    } else if (speed > 20.0 || car.drive.gear > 1) {
        launching_ = false;
        engaged_ = 0.0;
        gripping_ = false;
    }
    /// Of the throttle, in a second
    const double squeeze =
        launching_ ? js::max(2.2, 12.0 - 9.5 * wet) : js::max(1.2, 2.5 * (1.0 - 0.55 * wet));
    double forSpin = 1.0;
    if (wet > 0.15 && speed < 25.0) {
        const std::size_t first = vehicle.car().frontWheelDrive ? 0 : 2;
        const double spin =
            js::max(js::max(0.0, car.wheels[first].slipRatio), car.wheels[first + 1].slipRatio);
        const double most = 0.22 - 0.08 * wet;
        if (spin > most)
            forSpin = clamp(1.0 - (spin - most) * 3.5, 0.2, 1.0);
    }
    const double throttle = js::min(js::max(0.0, pedal), throttle_ + squeeze * kVehicleStep) * lift * forSpin;
    throttle_ = throttle;

    DriverInput input;
    // Before the aids, which then change what it looks at
    input.clutch = launchClutch(vehicle, aids, seen, throttle, pedal);
    input.throttle = throttle;
    input.brake = js::max(0.0, -pedal) * (steering.atLimit ? 0.5 : 1.0) * lift;

    const AutopilotData& data = vehicle.car().autopilot;
    AidDials dials{.levels = data.dry,
                   .traction = data.tractionSlips.empty() ? nullptr : &data.tractionSlips,
                   .abs = &vehicle.car().electronics.abs};
    if (wet > 0.2) {
        const double share = clamp((wet - 0.2) / 0.6, 0.0, 1.0);
        const auto between = [share](int dry, int soaked) {
            return static_cast<int>(js::round(dry + (std::max(dry, soaked) - dry) * share));
        };
        dials.levels = {.traction = between(data.dry.traction, data.wet.traction),
                        .tractionCut = between(data.dry.tractionCut, data.wet.tractionCut),
                        .abs = between(data.dry.abs, data.wet.abs)};
    }
    aids.apply(input, vehicle, dials, along, sideways);
    const double flex = 0.5 * (car.wheels[0].steeringFlex + car.wheels[1].steeringFlex);
    input.steer =
        clamp(-(steering.angle - flex) / vehicle.lock(), -1.0, 1.0);
    return input;
}

} // namespace lcd
