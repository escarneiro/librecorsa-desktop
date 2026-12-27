#pragma once

#include "sim/track.hpp"

#include <array>
#include <functional>
#include <span>
#include <vector>

/// How well the computer's drivers drive, by the game's setting, and what that makes of a car's own speeds
/// round a lap (the web's `ai-tuning.ts`). The web can tune a class or a stretch of a circuit by files; it
/// has one for GT3 cars, whose class every car here is in, and its values are constants here.
namespace lcd {

/// What a skill from 0 to 100 means. Between the web's rookie (0), amateur (35), pro (70) and alien (100),
/// straight
struct SkillLevel {
    /// Times a driver's pace
    double pace = 1.0;
    /// Share of the brakes kept in reserve
    double brakeReserve = 0.0;
    /// Times the speed in the corners
    double corners = 1.0;
    // How much a driver of no consistency at all differs, from lap to lap and from corner to corner
    double lapSpread = 0.0;
    double brakeSpread = 0.0;
    /// Proper mistakes a lap, for a usual driver
    double mistakes = 0.0;
    /// Times how far each driver is from the best
    double field = 1.0;
    /// Added to how careful a driver is with others, and times how hard it covers the inside
    double caution = 0.0;
    double covering = 1.0;
};
inline constexpr double kUsualSkill = 95.0;
SkillLevel skillLevel(double skill);

/// A part of the lap, from the start of the straight before a corner to the corner's end (m). Over the start
/// line `to` is less than `from`.
struct LapSection {
    double from = 0.0;
    double to = 0.0;

    bool has(double s, double length) const;
};
/// The lap in corners: those close together are one. Without corners' numbers, in parts of about 400 m.
std::vector<LapSection> lapSections(const Track& track);

/// The hardest that a car's own speeds round the lap brake at each speed, by whole m/s (`decelEnvelope`)
using BrakingBySpeed = std::array<float, 130>;
BrakingBySpeed brakingOf(std::span<const float> speeds, double length);

/// What a driver changes at one place
struct SpeedChange {
    double brakeReserve = 0.0;
    double corners = 1.0;
};
/// A car's own speeds as a driver takes them (`buildTargetSpeedProfile`): the corners and the braking for
/// them by `corners`, slower over crests, and braking earlier by the reserve
/// @param change by the metres along the lap
std::vector<double> targetSpeeds(std::span<const float> own, const Track& track,
                                 const std::function<SpeedChange(double)>& change,
                                 const BrakingBySpeed& braking);

} // namespace lcd
