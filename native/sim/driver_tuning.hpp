#pragma once

#include "sim/track.hpp"

#include <array>
#include <functional>
#include <span>
#include <vector>

/// How well the computer's drivers drive, by the game's setting, and what that makes of a car's own speeds
/// round a lap (the web's `ai-tuning.ts`). The web can tune a class or a stretch of a circuit by files; it
/// has one for each of its two classes, and their values are constants here.
namespace lcd {

struct CarData;

/// How the drivers of a whole race take cars like these. It is one for everybody in it, whatever they drive
struct RaceClass {
    /// Behind others they count on this much braking (m/s²)
    double braking = 16.0;
    /// And on no more in this very car, whatever it can do
    bool sameForAll = false;
    // For a usual driver, 0 to 1: how careful it is with others, how hard it covers the inside, how much it
    // lifts over crests, and how alike its laps are
    double caution = 0.25;
    double covering = 0.5;
    double crests = 0.2;
    double steadiness = 0.88;
};
/// Formula 1 cars, and everything else. (The web keeps the caution in 32 bits, where 0.3 is a little more)
inline constexpr RaceClass kFormulaClass{.braking = 32.0,
                                         .sameForAll = true,
                                         .caution = static_cast<double>(0.3F),
                                         .covering = 0.4,
                                         .crests = 0.0,
                                         .steadiness = 0.85};
inline constexpr RaceClass kGtClass{};
/// The class of a race that this car is in, as the player's, or the first driver's without one
const RaceClass& raceClassOf(const CarData& car);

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
/// @param crests see `RaceClass`
std::vector<double> targetSpeeds(std::span<const float> own, const Track& track,
                                 const std::function<SpeedChange(double)>& change,
                                 const BrakingBySpeed& braking, double crests = kGtClass.crests);

} // namespace lcd
