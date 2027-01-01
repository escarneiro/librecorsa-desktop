#pragma once

#include "career/ladder.hpp"

#include <optional>
#include <span>
#include <vector>

/// Opponents who follow the player's pace (the web's `adaptive-ai.ts`): the field's skill moves a little
/// after each round, by lap times alone. Skills are from 0 to 100; `seriesSkill` is the series' own
namespace lcd::career {

/// How far the player's pace is known
enum class Known { No, Almost, Yes };

/// Within what the series' Low and Expert levels set, and whole
int followingSkill(int seriesSkill, double skill);
/// Before the player has driven
int firstSkill(int seriesSkill);
/// The highest level that isn't above the skill
Level levelUnder(int seriesSkill, double skill);
/// The multiplier's part for the others' skill
double followingMultiplier(int seriesSkill, double skill);
/// @param rounds raced this season
Known knownFrom(int cleanLaps, int rounds);

/// A driver's pace in a field of that skill, from its own (`Rival::pace`)
double fieldPace(double skill, double own);
/// Of a driver at that pace (ms), from a reference lap that took `usual`
/// @param base the reference lap's part of a lap at full pace
double lapAt(double usual, double base, double pace);
/// The one whose lap a test day aims at: the last that is promoted. None in an empty field
std::optional<double> promotedPace(std::vector<double> paces, int places);
/// Of what is a number; none without one
std::optional<double> medianOf(std::span<const double> values);

/// A test day's best lap beside the one aimed at (ms)
struct TestLap {
    double best = 0.0;
    double aim = 0.0;
    /// What the aim was worked out with: the field's skill, that driver's own pace, the reference lap's base
    double skill = 0.0;
    double pace = 0.0;
    double base = 1.0;
};
/// Where the season starts, by the test day before it
int skillFromTest(int seriesSkill, const TestLap& lap);

/// What a race and its qualifying say of the pace (ms)
struct RacePace {
    /// Medians of whole, undisturbed laps; the player's only clean ones
    std::optional<double> player{};
    std::optional<double> field{};
    std::optional<double> playerQualifying{};
    std::optional<double> fieldQualifying{};
    double qualifyingBase = 1.0;

    bool operator==(const RacePace&) const = default;
};
/// After a race at `skill`: at most 3 up or 2 down. Qualifying can only raise it
/// @param pace the median driver's own
int skillFromRace(int seriesSkill, int skill, double pace, const RacePace& laps);

} // namespace lcd::career
