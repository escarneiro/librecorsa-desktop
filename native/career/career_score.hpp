#pragma once

#include "career/career.hpp"

#include <optional>
#include <string_view>
#include <vector>

/// What a race scores in a career (the web's `score-v2.ts`, and the first scoring for seasons that began on
/// it), line by line
namespace lcd::career {

struct ScoreLine {
    /// By the web's names: "completed", "cleanLaps", "led", "avgPos", "grid", "finish", "win", "podium",
    /// "fastestLap", "cleanRace"; "clean" only in the first scoring
    std::string_view id;
    bool bonus = false;
    double points = 0.0;
    /// None where there is no most
    std::optional<double> most{};
};

struct RaceScore {
    bool second = false;
    std::vector<ScoreLine> lines{};
    double performance = 0.0;
    double bonuses = 0.0;
    /// The first scoring uses the first three
    MultiplierParts parts{};
    double partsSum = 0.0;
    int retries = 0;
    /// What the mulligans left of it
    double retryShare = 1.0;
    double multiplier = 0.0;
    double score = 0.0;
    /// The others followed the player's pace
    bool following = false;

    double total() const { return performance + bonuses; }
};

/// 0.85 for each, but never under 0.55
double retryShare(int retries);

/// The first scoring
RaceScore firstScore(const RoundResult& round, const RaceSettings& race);
/// The second: laps, clean laps, laps led, places and bonuses, times the challenge taken on
/// @param seriesSkill the series' own; `skill` the others', where they follow the player's pace
RaceScore secondScore(const RoundResult& round, const RaceSettings& race, int seriesSkill,
                      std::optional<double> skill);
/// Of a round that has its score: as it was then, whatever the settings are now
RaceScore scoreOf(const RoundResult& round, bool second, const RaceSettings& race, int seriesSkill);

} // namespace lcd::career
