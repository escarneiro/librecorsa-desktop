#pragma once

#include "sim/track.hpp"

#include <cstddef>
#include <span>
#include <vector>

/// How fast a car can go round a circuit, worked out from a few numbers about the car (the web's
/// `speed-profile.ts`). m/s, unless it says otherwise.
namespace lcd {

/// Which of a circuit's fastest lines
enum class RacingLine { F1, Gt3, Road };
/// Metres right of the centreline
double lineOffset(const TrackSample& sample, RacingLine line);

/// What a car can do, as far as the plan needs it
struct SpeedModel {
    /// kg
    double mass = 0.0;
    // N for each (m/s)²
    double downforce = 0.0;
    double drag = 0.0;
    // The rear axle's, of the downforce and the weight
    double rearDownforce = 0.0;
    double rearWeight = 0.0;
    double frictionSideways = 0.0;
    double frictionAlong = 0.0;
    /// N
    double mostBraking = 0.0;
    /// At the wheels (W)
    double power = 0.0;
    double fastest = 0.0;
    /// The friction falls with the load on the tyres to the power of this
    double loadLoss = 0.0;
    /// In place of `downforce`, at every 5 m/s from 0: it changes as the car is pressed down
    std::vector<double> downforceAt{};
};

/// The web's 2026 Formula 1 car, the LC26. It gives each circuit's samples their planned speeds.
const SpeedModel& formula1Model();

/// One value for each of the circuit's samples
struct SpeedPlan {
    std::vector<double> speed;
    /// The fastest from which the car can still brake for all that comes
    std::vector<double> brakingLimit;
    /// To the next sample along the line (m)
    std::vector<double> steps;
};

/// @param hills count crests and slopes too
SpeedPlan planSpeeds(std::span<const TrackSample> samples, const SpeedModel& car, RacingLine line,
                     bool hills = false);

/// 0, 0.5 or 1: how much slower the plan is three samples on
double brakingZone(std::span<const double> speeds, std::size_t sample);

/// Where to brake, for showing it to the player
struct BrakingGuide {
    SpeedPlan plan;
    /// 0, 0.5 where a lift or a light brake will do, and 1 for hard braking
    std::vector<double> zones;
};
BrakingGuide brakingGuide(std::span<const TrackSample> samples, const SpeedModel& car, RacingLine line);

} // namespace lcd
