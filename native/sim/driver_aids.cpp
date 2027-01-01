#include "sim/driver_aids.hpp"

#include "core/jsmath.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace lcd {

namespace {

/// Level 1 to 12 as shares of the tyre's peak
using Scale = std::array<double, 12>;

// ---- Traction control

constexpr Scale kTractionScale{2.0, 1.3, 0.88, 0.81, 0.75, 0.69, 0.63, 0.58, 0.53, 0.49, 0.45, 0.42};

/// Below this slip is counted from the wheel's speed over the ground, as a share of this (m/s)
constexpr double kBlendSpeed = 40.0 / 3.6;
// Of both wheels' slips: the larger one's share and their mean's
constexpr double kLargerShare = 0.65;
constexpr double kMeanShare = 0.35;

// In a first stage it cuts a little, up to this slip too much, and in a second one more and more
constexpr double kFirstSlip = 0.03;
constexpr double kFirstCut = 0.25;
constexpr double kSecondSlope = 1.6;
constexpr double kSecondSlopeByDial = 3.2;
// What it leaves at least
constexpr double kLeast = 0.18;
constexpr double kLeastByDial = 0.011;
/// Of the rate it cuts at
constexpr double kReturnShare = 0.24;

// It also cuts for a slide on a wet road, past this share of the peak slip angle
constexpr double kSlideGain = 0.22;
constexpr double kSlideFrom = 0.45;
/// From this level on as much as that
constexpr double kFullSlideLevel = 3.0;
/// Of its return, when it's wet
constexpr double kWetReturnShare = 1.0 / 3.0;

// A road car's closes the throttle: at this much slip too much, to this, and so often a second
constexpr double kRoadClosedSlip = 0.12;
constexpr double kRoadLeast = 0.1;
constexpr double kRoadCloses = 10.0;
constexpr double kRoadOpens = 2.0;

// The player's on a car that raced without: it cuts sooner and deeper, and lets the power back slowly
constexpr double kAddedSlip = 0.76;
constexpr double kAddedFirstSlip = 0.36;
constexpr double kAddedFirstCut = 1.9;
constexpr double kAddedSecondSlope = 1.4;
constexpr double kAddedLeast = 0.5;
constexpr double kAddedReturn = 0.25;
/// Hz
constexpr double kAddedMostReturn = 5.8;

/// What the sideways slip leaves of a setting's `share` of the peak, as a share of it
double besideSlide(double share, double slide) {
    const double sideways = js::min(1.0, js::max(0.0, slide));
    return std::sqrt(js::max(0.0, share * share - sideways * sideways)) / share;
}

// ---- ABS

constexpr Scale kAbsScale{1.6, 1.2, 0.98, 0.93, 0.88, 0.84, 0.8, 0.76, 0.72, 0.68, 0.64, 0.6};

/// The player's on a dry road, on a car that raced without
constexpr Scale kAddedAbsScale{0.84, 0.79, 0.74, 0.7, 0.66, 0.62, 0.58, 0.55, 0.52, 0.48, 0.45, 0.42};

/// An endurance car's ABS at one level
struct EnduranceAbs {
    // Shares of the tyre's peak
    double front = 0.0;
    double rear = 0.0;
    /// Times how fast the pressure comes back
    double build = 1.0;
};
/// For the levels 1 to 12: qualifying, the race, worn tyres or bumps, and the wet
constexpr std::array<EnduranceAbs, 12> kEnduranceAbs{{{1.02, 0.92, 1.22},
                                                      {1.0, 0.9, 1.22},
                                                      {0.98, 0.88, 1.2},
                                                      {0.96, 0.84, 1.1},
                                                      {0.95, 0.83, 1.05},
                                                      {0.94, 0.81, 1.0},
                                                      {0.92, 0.8, 0.92},
                                                      {0.9, 0.78, 0.88},
                                                      {0.88, 0.76, 0.84},
                                                      {1.1, 0.88, 0.95},
                                                      {1.08, 0.86, 0.92},
                                                      {1.05, 0.84, 0.9}}};

/// How ABS works beside its slips. On a wet road all of it goes back to the plain ABS.
struct AbsManner {
    /// At most, times a second that it changes its mind
    double rate = std::numeric_limits<double>::infinity();
    // Shares of the plain ABS's
    double build = 1.0;
    double lookahead = 1.0;
    /// How far each wheel goes its own way past the one that is let through least
    double ownWay = 1.0;
    // The pump's cycles: Hz, the part of each in which it lets pressure out, and how much
    double pumps = 0.0;
    double duty = 0.0;
    double depth = 0.0;
};
constexpr AbsManner kAddedAbs{.rate = 75.0,
                              .build = 0.54,
                              .lookahead = 0.65,
                              .ownWay = 0.48,
                              .pumps = 10.5,
                              .duty = 0.28,
                              .depth = 0.68};
constexpr double kAddedWetRate = 240.0;
/// The player's on a car that raced with it
constexpr AbsManner kRacedAbs{.lookahead = 0.82, .pumps = 13.0, .duty = 0.16, .depth = 0.52};
/// ABS is at work below this share of the pressure, and its pump lets all of it out from so much less on
constexpr double kAbsWorks = 0.995;
constexpr double kAbsWorksFully = 0.03;

/// It leaves the brakes alone below this (m/s)
constexpr double kLeastAbsSpeed = 1.5;
// Less slip for a rear wheel that slides sideways, past an angle (rad)
constexpr double kGuardGain = 1.4;
constexpr double kGuardFrom = 0.03;
constexpr double kGuardLeast = 0.72;

/// The slip for a level, from a table for the levels 12 to 1
double fromTable(const std::vector<double>& table, int level) {
    return table[std::clamp<std::size_t>(static_cast<std::size_t>(12 - level), 0, table.size() - 1)];
}
double fromScale(const Scale& scale, int level) {
    return scale[static_cast<std::size_t>(level - 1)];
}

} // namespace

void DriverAids::reset(const Vehicle& vehicle) {
    traction_ = 1.0;
    leastBraking_ = 1.0;
    channels_ = {};
    pumping_ = 0.0;
    for (std::size_t i = 0; i < spins_.size(); i++)
        spins_[i] = vehicle.state().wheels[i].spin;
}

void DriverAids::apply(DriverInput& input, const Vehicle& vehicle, const AidDials& dials, double along,
                       double sideways) {
    limitSpin(input, vehicle, dials, sideways);
    limitLocking(input, vehicle, dials, along);
    for (std::size_t i = 0; i < spins_.size(); i++)
        spins_[i] = vehicle.state().wheels[i].spin;
}

void DriverAids::limitSpin(DriverInput& input, const Vehicle& vehicle, const AidDials& dials,
                           double sideways) {
    input.ignition = 1.0;
    const int level = std::clamp(dials.levels.traction, 0, 12);
    const ElectronicsData& data = vehicle.car().electronics;
    const bool byDriver = dials.traction == nullptr;
    const double setting = level > 0 ? fromTable(byDriver ? data.traction : *dials.traction, level) : 0.0;
    if (!(setting > 0.0)) {
        traction_ = 1.0;
        return;
    }
    const bool front = vehicle.car().frontWheelDrive;
    const VehicleWheel& left = vehicle.state().wheels[front ? 0 : 2];
    const VehicleWheel& right = vehicle.state().wheels[front ? 1 : 3];
    const double dryPeak = vehicle.tyre(front).peakDriving;
    const auto seen = [&](const VehicleWheel& wheel) {
        return DrivenWheel{.peak = wheel.peakDriving,
                           .dryPeak = dryPeak,
                           .grip = wheel.grip,
                           .peakAngle = wheel.peakSlipAngle};
    };
    const double usualAngle = js::max(0.05, vehicle.tyre(true).data.force.peakSlipAngle * kRadians);
    const TractionAim aim = tractionAim(setting, seen(left), seen(right), usualAngle);

    // Less slip in a bend
    const double slide = js::max(std::abs(left.slipAngle), std::abs(right.slipAngle)) / aim.peakAngle;
    const double lightness = byDriver ? js::min(1.0, (level - 1) / (kFullSlideLevel - 1.0)) : 1.0;
    const ElectronicsData::Slide heeded = vehicle.surroundings.water > 0.0
                                              ? ElectronicsData::Slide{.gain = kSlideGain, .from = kSlideFrom}
                                              : data.drySlide.value_or(ElectronicsData::Slide{});
    double slideGain = heeded.gain * lightness;
    double slideFrom = heeded.from;
    if (data.slideDial) {
        // From 1, the most slide before it cuts, to 12, about the car's own in the middle; 0 is off
        const int dial = std::clamp(dials.levels.slide.value_or(dials.levels.traction), 0, 12);
        const ElectronicsData::Slide own =
            vehicle.surroundings.water > 0.0
                ? heeded
                : data.drySlide.value_or(ElectronicsData::Slide{.gain = kSlideGain, .from = kSlideFrom});
        const double turned = (dial - 1) / 11.0;
        slideGain = dial > 0 ? own.gain * (0.45 + 1.1 * turned) : 0.0;
        slideFrom = own.from * (1.45 - 0.9 * turned);
    }
    const double forSlide = slideGain > 0.0 ? slideGain * js::max(0.0, slide - slideFrom) : 0.0;
    const ElectronicsData::Tightening& tight = data.tightening;
    double cornering = js::max(
        tight.least, 1.0 - tight.gain * js::pow(std::abs(sideways) / kGravity, tight.exponent) - forSlide);
    if (data.steered) {
        const ChassisData& chassis = vehicle.car().chassis;
        const double turned = std::abs(steering) * chassis.steeringLock * chassis.steeringRatio;
        cornering = js::max(tight.least, cornering * (1.0 - (1.0 - data.steered->least) * lightness *
                                                                js::min(1.0, turned / data.steered->full)));
    }

    double wanted = setting * aim.scale * cornering;
    // The player's on a car that raced without traction control
    const bool added = byDriver && vehicle.car().pro.traction == 0 && !data.roadTraction;
    const double milder = added && lightness > 0.0 ? 1.0 - lightness * (1.0 - kAddedSlip) : 1.0;
    wanted *= milder;
    double firstSlip = kFirstSlip;
    double returnShare = kReturnShare;
    const double wet = byDriver ? clamp(vehicle.surroundings.wetness, 0.0, 1.0) : 0.0;
    if (wet > 0.0) {
        // A share of the tyre's peak as it is now, not as it was when dry
        const double share =
            level == 1 ? data.loosestShare.value_or(kTractionScale[0]) : fromScale(kTractionScale, level);
        const double caution = lowGripCaution(js::min(left.grip, right.grip));
        const double beside = 1.0 - lightness * (1.0 - besideSlide(share, slide));
        const double wetWanted = share * milder * aim.peak * caution * beside * cornering;
        wanted += (wetWanted - wanted) * wet;
        firstSlip *= 1.0 - wet * (1.0 - js::min(1.0, (aim.peak * share) / setting));
        returnShare *= 1.0 - wet * (1.0 - kWetReturnShare);
    }
    if (added) {
        firstSlip *= kAddedFirstSlip;
        returnShare *= kAddedReturn;
    }

    const bool slow = vehicle.speed() < kBlendSpeed;
    const auto slipOf = [&](const VehicleWheel& wheel) {
        return slow ? js::max(0.0, wheel.spin * wheel.rollingRadius - wheel.speedAlong) / kBlendSpeed
                    : js::max(0.0, wheel.slipRatio);
    };
    const auto slipOfAxle = [&](const VehicleWheel& one, const VehicleWheel& two) {
        const double a = slipOf(one);
        const double b = slipOf(two);
        return kLargerShare * js::max(a, b) + kMeanShare * (0.5 * (a + b));
    };
    double slip = slipOfAxle(left, right);
    // With four-wheel drive the axle that spins more; the slide is still the first one's
    if (vehicle.car().fourWheelDrive)
        slip = js::max(slip, slipOfAxle(vehicle.state().wheels[front ? 2 : 0], vehicle.state().wheels[front ? 3 : 1]));
    const double excess = js::max(0.0, slip - wanted);

    const auto follow = [&](double to, double closing, double opening) {
        traction_ += (to - traction_) * js::min(1.0, (to < traction_ ? closing : opening) * kVehicleStep);
    };
    if (data.roadTraction) {
        const double to = excess > 0.0 ? js::max(kRoadLeast, 1.0 - excess / kRoadClosedSlip) : 1.0;
        follow(to, kRoadCloses, kRoadOpens);
        input.throttle *= traction_;
        return;
    }
    const double depth = std::clamp(dials.levels.tractionCut, 1, 12);
    const double dial = (depth - 1.0) / 11.0;
    const double first =
        js::min(1.0, excess / firstSlip) * kFirstCut * (added ? kAddedFirstCut : 1.0) * (0.55 + 0.45 * dial);
    const double second = excess > firstSlip ? ((excess - firstSlip) / js::max(0.04, aim.peak)) *
                                                   (kSecondSlope + kSecondSlopeByDial * dial) *
                                                   (added ? kAddedSecondSlope : 1.0)
                                             : 0.0;
    const double usualLeast = kLeast - kLeastByDial * depth;
    const double least = js::max(0.05, added ? usualLeast * kAddedLeast : usualLeast);
    const double opening = data.tractionRate * returnShare;
    follow(excess > 0.0 ? js::max(least, 1.0 - first - second) : 1.0, data.tractionRate,
           added ? js::min(kAddedMostReturn, opening) : opening);
    input.ignition = traction_;
}

void DriverAids::limitLocking(DriverInput& input, const Vehicle& vehicle, const AidDials& dials,
                              double along) {
    const int level = std::clamp(dials.levels.abs, 0, 12);
    const double speed = vehicle.speed();
    const bool on = level > 0 && (!dials.abs || fromTable(*dials.abs, level) > 0.0);
    if (leastBraking_ == 1.0) {
        for (AbsChannel& channel : channels_)
            channel.pressure = 1.0;
        pumping_ = 0.0;
    }
    if (!on || !(speed > kLeastAbsSpeed) || !(input.brake > 0.01)) {
        leastBraking_ = 1.0;
        channels_ = {};
        pumping_ = 0.0;
        input.brakes = {1.0, 1.0, 1.0, 1.0};
        return;
    }
    const auto& wheels = vehicle.state().wheels;
    const bool byDriver = dials.abs == nullptr;
    /// The player's on a car that raced without
    const bool added = byDriver && !(vehicle.car().pro.abs > 0);
    const AbsManner manner = !byDriver ? AbsManner{} : added ? kAddedAbs : kRacedAbs;
    const double wet =
        clamp(js::max(vehicle.surroundings.wetness, vehicle.surroundings.water / 1.0), 0.0, 1.0);
    // On loose ground too it looks as far ahead as the plain one
    const double slippery =
        added ? wet : js::max(wet, clamp((0.95 - js::min(wheels[0].grip, wheels[1].grip)) / 0.08, 0.0, 1.0));
    const auto towardsPlain = [](double from, double share) { return from + (1.0 - from) * share; };
    const double usualRate = vehicle.car().electronics.absRate;
    const EnduranceAbs* map = vehicle.car().electronics.enduranceAbs
                                  ? &kEnduranceAbs[static_cast<std::size_t>(level - 1)]
                                  : nullptr;
    const AbsSettings settings{
        .rate = added ? js::min(usualRate, manner.rate + (kAddedWetRate - manner.rate) * wet) : usualRate,
        .releaseShare = 0.65,
        .buildShare = 0.16,
        .buildScale = (map ? map->build : 1.0) * towardsPlain(manner.build, wet),
        .gain = 12.5,
        .least = 0.08,
        .lookahead = 0.016 * towardsPlain(manner.lookahead, slippery)};
    const double slowing = js::max(0.0, -along);
    const double depth = manner.depth * (1.0 - wet);
    const bool venting =
        manner.pumps > 0.0 && depth > 0.0 && leastBraking_ < kAbsWorks && pumping_ < manner.duty;
    double least = 1.0;
    for (std::size_t i = 0; i < channels_.size(); i++) {
        const VehicleWheel& wheel = wheels[i];
        AbsAim aim{
            .peak = wheel.peakBraking, .dryPeak = vehicle.tyre(wheel.front).peakBraking, .grip = wheel.grip};
        if (!wheel.front)
            aim.cornering =
                js::max(kGuardLeast, 1.0 - kGuardGain * js::max(0.0, std::abs(wheel.slipAngle) - kGuardFrom));
        if (dials.abs && map)
            aim.peakShare = wheel.front ? map->front : map->rear;
        else if (dials.abs)
            aim.drySlip = fromTable(*dials.abs, level);
        else
            aim.peakShare = added ? fromScale(kAddedAbsScale, level) +
                                        (fromScale(kAbsScale, level) - fromScale(kAddedAbsScale, level)) * wet
                                  : fromScale(kAbsScale, level);
        if (map && !dials.abs && !wheel.front)
            aim.peakShare = (*aim.peakShare * map->rear) / map->front;
        const AbsInput seen{.slip = -wheel.slipRatio,
                            .wantedSlip = absSlip(aim),
                            .wheelAcceleration = (wheel.spin - spins_[i]) / kVehicleStep,
                            .carDeceleration = slowing / js::max(0.15, wheel.rollingRadius),
                            .radius = wheel.rollingRadius,
                            .speed = speed,
                            .grip = wheel.grip,
                            .step = kVehicleStep};
        const double before = channels_[i].pressure;
        stepAbs(channels_[i], seen, settings);
        // No pressure comes back while the pump lets it out
        if (venting && channels_[i].pressure > before)
            channels_[i].pressure = before;
        least = js::min(least, channels_[i].pressure);
    }
    const bool works = least < kAbsWorks;
    pumping_ = manner.pumps > 0.0 && works ? std::fmod(pumping_ + kVehicleStep * manner.pumps, 1.0) : 0.0;
    const double left = depth > 0.0 && works ? absVent(pumping_, manner.duty, depth) : 1.0;
    const double ownWay = towardsPlain(manner.ownWay, wet);
    leastBraking_ = 1.0;
    for (std::size_t i = 0; i < channels_.size(); i++) {
        const double own = channels_[i].pressure;
        const double shared = added && least < 1.0 ? least + ownWay * (own - least) : own;
        const double working = clamp((kAbsWorks - shared) / kAbsWorksFully, 0.0, 1.0);
        input.brakes[i] = shared * (1.0 - working * (1.0 - left));
        leastBraking_ = js::min(leastBraking_, input.brakes[i]);
    }
}

} // namespace lcd
