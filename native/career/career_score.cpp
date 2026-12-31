#include "career/career_score.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <numeric>

namespace lcd::career {

namespace {

constexpr std::array kLevelPart{8.0, 14.0, 20.0, 26.0};
constexpr std::array kLengthPart{0.0, 2.0, 4.0, 6.0};
constexpr std::array kDamagePart{0.0, 1.0, 3.0};

double& part(MultiplierParts& parts, MultiplierPart which) {
    return parts.at(static_cast<std::size_t>(which));
}

MultiplierParts settingsParts(const RaceSettings& race) {
    MultiplierParts out{};
    part(out, MultiplierPart::Rivals) = kLevelPart.at(static_cast<std::size_t>(race.level));
    part(out, MultiplierPart::Length) = kLengthPart.at(static_cast<std::size_t>(race.length));
    part(out, MultiplierPart::Damage) = kDamagePart.at(static_cast<std::size_t>(race.damage));
    return out;
}

double hundredths(double x) {
    return js::round(x * 100.0) / 100.0;
}

/// All for the first of `n`, nothing for the last
double placeShare(double place, int n) {
    if (n <= 1)
        return place <= 1.0 ? 1.0 : 0.0;
    return clamp((n - place) / (n - 1), 0.0, 1.0);
}

double incidentsPart(const RoundResult& round) {
    // Laps of the autopilot aren't clean: without a clean lap there is nothing to reward
    if (!round.incidents || (round.cleanLaps && *round.cleanLaps <= 0))
        return 0.0;
    const int n = *round.incidents;
    return n <= 0 ? 3.0 : n <= 2 ? 2.0 : n <= 4 ? 1.0 : 0.0;
}

void addUp(RaceScore& score) {
    score.performance = score.bonuses = 0.0;
    for (const ScoreLine& line : score.lines)
        (line.bonus ? score.bonuses : score.performance) += line.points;
}

double sumOf(const MultiplierParts& parts) {
    return std::accumulate(parts.begin(), parts.end(), 0.0);
}

} // namespace

double retryShare(int retries) {
    return std::max(0.55, js::pow(0.85, std::max(0, retries)));
}

RaceScore firstScore(const RoundResult& round, const RaceSettings& race) {
    const auto places = [&](int place) { return static_cast<double>(std::max(0, race.grid + 1 - place)); };
    RaceScore out;
    out.lines = {
        {"finish", false, round.out ? 0.0 : places(round.place) * 12.0},
        {"grid", false, places(round.grid) * 4.0},
        {"led", false, round.lapsLed * 5.0},
        {"completed", false, js::round((100.0 * round.lapsDone) / std::max(1, round.laps)), 100.0},
        {"clean", true,
         round.out || round.penalty > 3.0 ? 0.0
         : round.penalty <= 0.0           ? 40.0
                                          : 15.0,
         40.0},
        {"podium", true,
         round.out || round.place > 3 ? 0.0
         : round.place == 1           ? 60.0
                                      : 25.0,
         60.0},
    };
    addUp(out);
    out.parts = settingsParts(race);
    out.partsSum = out.multiplier = sumOf(out.parts);
    out.score = out.total() * out.multiplier;
    return out;
}

RaceScore secondScore(const RoundResult& round, const RaceSettings& race, int seriesSkill,
                      std::optional<double> skill) {
    const double laps = std::max(1, round.laps);
    const double done = clamp(round.lapsDone, 0.0, laps);
    const double clean = clamp(round.cleanLaps.value_or(0), 0.0, done);
    const double led = clamp(round.lapsLed, 0.0, laps);
    const int cars = std::max(1, race.grid);
    const bool finished = !round.out;
    const auto share = [](std::string_view id, double most, double of) {
        return ScoreLine{id, false, js::round(most * of), most};
    };
    const auto bonus = [](std::string_view id, double most, bool won) {
        return ScoreLine{id, true, won ? most : 0.0, most};
    };
    RaceScore out;
    out.second = true;
    out.lines = {
        share("completed", 100.0, done / laps),
        share("cleanLaps", 200.0, clean / laps),
        share("led", 300.0, led / laps),
        share("avgPos", 40.0, done > 0.0 && round.meanPlace ? placeShare(*round.meanPlace, cars) : 0.0),
        share("grid", 40.0, race.qualifying > 0 ? placeShare(round.grid, cars) : 0.0),
        share("finish", 60.0, finished ? placeShare(round.place, cars) : 0.0),
        bonus("win", 50.0, finished && round.place == 1),
        bonus("podium", 25.0, finished && round.place >= 2 && round.place <= 3),
        bonus("fastestLap", 20.0, finished && round.fastestLap),
        bonus("cleanRace", 30.0, finished && round.incidents == 0 && round.cleanLaps.value_or(1) > 0),
    };
    addUp(out);
    out.parts = settingsParts(race);
    out.following = race.following && skill.has_value();
    if (out.following)
        part(out.parts, MultiplierPart::Rivals) = followingMultiplier(seriesSkill, *skill);
    part(out.parts, MultiplierPart::Incidents) = incidentsPart(round);
    // One for each step of realism above the lowest
    part(out.parts, MultiplierPart::Realism) = round.realism.value_or(0);
    out.partsSum = hundredths(sumOf(out.parts));
    out.retries = std::max(0, round.retries.value_or(0));
    out.retryShare = retryShare(out.retries);
    out.multiplier = hundredths(out.partsSum * out.retryShare);
    out.score = js::round(out.total() * out.multiplier);
    return out;
}

RaceScore scoreOf(const RoundResult& round, bool second, const RaceSettings& race, int seriesSkill) {
    RaceScore out;
    if (second) {
        // The grid's line by its place alone: without qualifying the player starts last, which gives nothing
        RaceSettings then = race;
        then.qualifying = 1;
        then.following = round.skill.has_value();
        out = secondScore(round, then, seriesSkill, round.skill);
        if (round.parts) {
            out.parts = *round.parts;
            out.partsSum = hundredths(sumOf(out.parts));
        }
    } else {
        out = firstScore(round, race);
    }
    out.multiplier = round.multiplier;
    out.score = round.score;
    return out;
}

} // namespace lcd::career
