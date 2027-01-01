#include "sim/autopilot.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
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

// What the best driver (skill 100) does over a good one (70): faster round the lap, later for the brakes (s), with this
// share of the car's measured braking, and quicker on the throttle (a second)
constexpr double kMasterPace = 0.045;
constexpr double kMasterLead = 0.02;
constexpr double kUsualBraking = 0.95;
constexpr double kMasterBraking = 1.03;
constexpr double kSqueeze = 2.5;
constexpr double kMasterSqueeze = 0.8;

// Beside its line for other cars: clear of barriers by this much (m), and back in for them by no more than this for each
// metre of the way, looked at every so many metres
constexpr double kWallRoom = 0.6;
constexpr double kRoomSlope = 0.025;
constexpr double kRoomStep = 0.5;
constexpr double kNoWall = 1e4;
/// Further from its line than this for other cars, it learns nothing of a corner (m)
constexpr double kOffsetToLearn = 0.5;
/// A cap this low holds a standing car at the start (m/s)
constexpr double kHeld = 0.1;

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

double Autopilot::mastery() const {
    return clamp((skill - 70.0) / 30.0, 0.0, 1.0);
}

/// `offset`, no further than barriers let it
double Autopilot::heldByWalls(const Vehicle& vehicle, double s) {
    if (!wallRoom_) {
        const CarData& car = vehicle.car();
        const double keep = 0.5 * js::max(car.front.track + vehicle.tyre(true).data.size.width,
                                          car.rear.track + vehicle.tyre(false).data.size.width) +
                            kWallRoom;
        const auto n = static_cast<std::size_t>(js::max(16.0, std::ceil(track_.length() / kRoomStep)));
        WallRoom& room = wallRoom_.emplace(WallRoom{});
        room.step = track_.length() / static_cast<double>(n);
        for (std::size_t i = 0; i < n; i++) {
            const TrackSample sample = track_.sampleAt(static_cast<double>(i) * room.step);
            const double line = lineOffset(sample, line_.line());
            const double right = sample.wall.right;
            const double left = sample.wall.left;
            room.right.push_back(static_cast<float>(std::isfinite(right) ? right - keep - line : kNoWall));
            room.left.push_back(static_cast<float>(std::isfinite(left) ? left - keep + line : kNoWall));
        }
        const double rise = kRoomSlope * room.step;
        for (std::vector<float>* side : {&room.left, &room.right}) {
            const auto hold = [&](std::size_t i, int by) {
                (*side)[i] = static_cast<float>(js::min(static_cast<double>((*side)[i]),
                                                        static_cast<double>((*side)[around(i, by, n)]) + rise));
            };
            // Twice round, so that it also holds over the start line
            for (std::size_t k = 2 * n; k-- > 0;)
                hold(k % n, 1);
            for (std::size_t k = 0; k < 2 * n; k++)
                hold(k % n, -1);
            for (float& x : *side)
                x = std::max(0.0F, x);
        }
    }
    return offset > 0.0 ? js::min(offset, alongRing(std::span<const float>(wallRoom_->right), s, wallRoom_->step))
                        : js::max(offset, -alongRing(std::span<const float>(wallRoom_->left), s, wallRoom_->step));
}

double Autopilot::target(const Vehicle& vehicle, const TrackSample& sample) {
    return line_.at(sample, offset == 0.0 ? 0.0 : heldByWalls(vehicle, sample.s));
}

/// How sharply to turn now (1/m), positive to the left: to a point of the line ahead, and back to the line
double Autopilot::bendTo(const Vehicle& vehicle, const Seen& seen) {
    const VehicleState& car = vehicle.state();
    const TrackSample ahead =
        track_.sampleAt(std::fmod(seen.on.s + js::max(10.0, (seen.speed * 0.55) / steeringGain), track_.length()));
    const double aside = target(vehicle, ahead);
    const double x = ahead.position.x + ahead.binormal.x * aside - car.position.x;
    const double z = ahead.position.z + ahead.binormal.z * aside - car.position.z;
    const double angle =
        js::atan2(x * seen.left.x + z * seen.left.z, x * seen.forward.x + z * seen.forward.z);
    const double bend = (2.0 * js::sin(angle)) / js::max(5.0, js::hypot(x, z));

    const Vector3& right = seen.on.sample.binormal;
    const double size = flatLength(right);
    const double toLeft = (right.x * seen.left.x + right.z * seen.left.z) / size;
    const double away = (target(vehicle, seen.on.sample) - seen.on.lateral) * toLeft;
    const double drifting = -((car.velocity.x * right.x + car.velocity.z * right.z) / size) * toLeft;
    const double pull =
        clamp((kLinePull * away + kLineDamping * drifting) * steeringGain, -kMostLinePull, kMostLinePull);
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
    const double own = speeds.empty() ? line_.speedAt(s)
                                      : alongRing(std::span<const double>(speeds), s,
                                                  track_.length() / static_cast<double>(speeds.size()));
    const double limit = line_.measured() ? own : js::min(track_.brakingLimitAt(s) / 3.6, own);
    const double mastered = wet <= kWet ? 1.0 + kMasterPace * mastery() : 1.0;
    // What corners are planned with over the measured grip is for a dry road only
    const double forWet = line_.measured() ? js::pow(line_.gain(), -0.5 * clamp(wet / kWet, 0.0, 1.0)) : 1.0;
    return limit * pace * mastered * forWet;
}

/// The fastest from which the car can brake for all that comes
Autopilot::Speed Autopilot::wantedSpeed(const Vehicle& vehicle, const Seen& seen) {
    const double speed = seen.speed;
    const double wet = wetShare(vehicle, speed);
    const double lead = js::max(4.0, speed * (seen.wet > kWet ? kLeadWet : kLead - kMasterLead * mastery()));
    /// What the car is planned to brake with
    const auto brakingAt = [&, used = kUsualBraking + (kMasterBraking - kUsualBraking) * mastery()](double v) {
        return line_.braking(v, wet, used);
    };
    double wanted = cap;
    /// The place that sets it: how far on, and the braking for it (m/s²)
    std::optional<int> setBy;
    double brakingFor = 0.0;
    for (int ahead = 0; ahead <= 300; ahead += 5) {
        const double distance = ahead;
        const double then = limitAt(std::fmod(seen.on.s + lead + distance, track_.length()), seen.wet);
        if (then >= wanted)
            continue;
        const double braking = brakingAt(then);
        const double now = js::min(speed, std::sqrt(then * then + 2.0 * braking * distance));
        const double mean = 0.5 * (braking + brakingAt(now));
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
    const double away = std::abs(target(vehicle, seen.on.sample) - seen.on.lateral);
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
    const double half = sample.width / 2.0;
    double pastRoad = std::abs(seen.on.lateral) - half;
    if (pastRoad > kPastRoad) {
        // On a kerb that its line takes it is still where it should be
        const auto [low, high] = line_.range(sample);
        pastRoad -= js::max(0.0, (seen.on.lateral >= 0.0 ? high : -low) - half);
    }
    const bool learnt =
        learning_->observe({.s = seen.on.s,
                            .speed = seen.speed,
                            .limit = limitAt(seen.on.s, seen.wet),
                            .planned = line_.speedAt(seen.on.s),
                            .away = std::abs(target(vehicle, sample) - seen.on.lateral),
                            .slide = steering.sliding,
                            .off = offTrack || pastRoad > kPastRoad,
                            .disturbed = vehicle.surroundings.wetness > kDryEnough ||
                                         cap < seen.speed * 1.05 || std::abs(offset) > kOffsetToLearn,
                            .use = js::max(used(0), used(2)),
                            .turning = std::abs(seen.speed * steering.turning),
                            .step = kVehicleStep});
    if (learnt)
        line_.plan(learning_->shares());
}

/// The engine's speed to start off with (rpm)
static double launchRpm(const CarData& car, double wet) {
    const double closes = car.clutch.closes;
    const double idle = car.engine.idle;
    const double limiter = car.gearbox.limiter;
    if (car.clutch.launch || !(closes < kLazyClutch))
        return js::max(closes, car.clutch.launch.value_or(closes + 500.0) * (1.0 - 0.15 * wet));
    const double share = 0.62 - 0.28 * wet;
    return js::min(limiter * 0.82, js::max(closes + 600.0, idle + share * (limiter - idle)));
}

/// How far to hold the clutch pedal while starting off
double Autopilot::launchClutch(const Vehicle& vehicle, const DriverAids& aids, const Seen& seen,
                               double throttle, double pedal) {
    const CarData& car = vehicle.car();
    const Drivetrain& drive = vehicle.state().drive;
    const bool byPedal = !car.clutch.launch && car.clutch.closes < kLazyClutch;
    if (!launching_ || !byPedal || drive.gear != 1 || !(throttle > 0.25) || !(pedal > 0.0))
        return 0.0;
    const double wanted = launchRpm(car, seen.wet);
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

AidDials Autopilot::dials(const CarData& car, double wet) const {
    const AutopilotData& data = car.autopilot;
    AidDials out{.levels = data.dry,
                 .traction = data.tractionSlips.empty() ? nullptr : &data.tractionSlips,
                 .abs = &car.electronics.abs};
    if (wet > 0.2) {
        const double share = clamp((wet - 0.2) / 0.6, 0.0, 1.0);
        const auto between = [share](int dry, int soaked) {
            return static_cast<int>(js::round(dry + (std::max(dry, soaked) - dry) * share));
        };
        out.levels = {.traction = between(data.dry.traction, data.wet.traction),
                      .tractionCut = between(data.dry.tractionCut, data.wet.tractionCut),
                      .abs = between(data.dry.abs, data.wet.abs),
                      .slide = data.dry.slide && data.wet.slide
                                   ? std::optional(between(*data.dry.slide, *data.wet.slide))
                                   : data.dry.slide};
    } else if (wet <= kWet && mastery() > 0.0) {
        out.levels.abs = data.dry.abs > 0 ? std::max(3, static_cast<int>(js::round(data.dry.abs - mastery()))) : 0;
    }
    return out;
}

double Autopilot::revs(const Vehicle& vehicle, double wet) {
    return clamp((launchRpm(vehicle.car(), wet) - vehicle.engineRpm()) / 1400.0, 0.12, 0.9);
}

/// On the brakes with the clutch open and the engine at the speed to start off with
DriverInput Autopilot::waitForStart(const Vehicle& vehicle, DriverAids& aids, const Seen& seen, double along,
                                    double sideways) {
    launching_ = true;
    engaged_ = 0.0;
    pedal_ = 0.0;
    throttle_ = 0.0;
    DriverInput input;
    input.throttle = revs(vehicle, seen.wet);
    input.brake = 1.0;
    aids.apply(input, vehicle, dials(vehicle.car(), seen.wet), along, sideways);
    input.clutch = 1.0;
    return input;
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
    if (speed < 1.0 && cap <= kHeld && car.drive.gear == 1)
        return waitForStart(vehicle, aids, seen, along, sideways);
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
        launching_ ? js::max(2.2, 12.0 - 9.5 * wet) : js::max(1.2, (kSqueeze + kMasterSqueeze * mastery()) * (1.0 - 0.55 * wet));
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

    aids.apply(input, vehicle, dials(vehicle.car(), wet), along, sideways);
    const double flex = 0.5 * (car.wheels[0].steeringFlex + car.wheels[1].steeringFlex);
    input.steer =
        clamp(-(steering.angle - flex) / vehicle.lock(), -1.0, 1.0);
    input.flaps = car.flaps.available && !car.flaps.opening && input.throttle > 0.95;
    return input;
}

} // namespace lcd
