#include "career/career_pace.hpp"

#include "core/jsmath.hpp"
#include "sim/driver_tuning.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::career {

namespace {

/// How much of a lap's time a pace under the full one costs
constexpr double kSlope = 0.65;
/// A lap this close to the other changes nothing (share of its time)
constexpr double kSame = 0.003;
constexpr int kMostUp = 3;
constexpr int kMostDown = 2;

struct Anchor {
    double offset;
    double multiplier;
};
constexpr std::array kMultipliers{Anchor{-16.0, 8.0}, Anchor{-8.0, 14.0}, Anchor{0.0, 20.0},
                                  Anchor{7.0, 26.0}};
/// Under what the Expert level gives
constexpr double kMostMultiplier = 23.0;

bool same(double lap, double reference) {
    return std::abs(lap - reference) <= kSame * reference;
}

/// The lowest skill at which a driver of that own pace runs at `pace`
double skillForPace(double pace, double own) {
    if (!std::isfinite(pace) || fieldPace(0.0, own) >= pace)
        return 0.0;
    if (fieldPace(100.0, own) < pace)
        return 100.0;
    double low = 0.0;
    double high = 100.0;
    for (int i = 0; i < 40; i++) {
        const double middle = (low + high) / 2.0;
        (fieldPace(middle, own) >= pace ? high : low) = middle;
    }
    return high;
}

/// At which the driver who took `reference` in a field of `skill` would take `lap`
double skillForLap(double lap, double reference, double skill, double own, double base) {
    const double unit = reference / (base + kSlope * (1.0 - fieldPace(skill, own)));
    return skillForPace(1.0 - (lap / unit - base) / kSlope, own);
}

bool isTime(const std::optional<double>& ms) {
    return ms && std::isfinite(*ms) && *ms > 0.0;
}

} // namespace

int followingSkill(int seriesSkill, double skill) {
    if (!std::isfinite(skill))
        return firstSkill(seriesSkill);
    return static_cast<int>(std::clamp(js::round(skill),
                                       static_cast<double>(skillFor(seriesSkill, Level::Low)),
                                       static_cast<double>(skillFor(seriesSkill, Level::Expert))));
}

int firstSkill(int seriesSkill) {
    return skillFor(seriesSkill, Level::Medium);
}

Level levelUnder(int seriesSkill, double skill) {
    Level out = Level::Low;
    for (const Level level : kLevels)
        if (skillFor(seriesSkill, level) <= skill)
            out = level;
    return out;
}

double followingMultiplier(int seriesSkill, double skill) {
    const double offset = clamp(skill - seriesSkill, kMultipliers.front().offset, kMultipliers.back().offset);
    std::size_t i = 0;
    while (i < kMultipliers.size() - 2 && offset > kMultipliers[i + 1].offset)
        i++;
    const Anchor& a = kMultipliers[i];
    const Anchor& b = kMultipliers[i + 1];
    const double multiplier =
        a.multiplier + ((b.multiplier - a.multiplier) * (offset - a.offset)) / (b.offset - a.offset);
    return js::round(std::min(kMostMultiplier, multiplier) * 10.0) / 10.0;
}

Known knownFrom(int cleanLaps, int rounds) {
    return rounds > 0 || cleanLaps >= 3 ? Known::Yes : cleanLaps >= 1 ? Known::Almost : Known::No;
}

double fieldPace(double skill, double own) {
    const SkillLevel level = skillLevel(skill);
    return std::min(0.999, (1.0 - (1.0 - own) * level.field) * level.pace);
}

double lapAt(double usual, double base, double pace) {
    return js::round(usual * (base + kSlope * (1.0 - pace)));
}

std::optional<double> promotedPace(std::vector<double> paces, int places) {
    if (paces.empty())
        return std::nullopt;
    std::ranges::sort(paces, std::greater{});
    return paces[static_cast<std::size_t>(std::clamp(places - 1, 0, static_cast<int>(paces.size()) - 1))];
}

std::optional<double> medianOf(std::span<const double> values) {
    std::vector<double> sorted;
    std::ranges::copy_if(values, std::back_inserter(sorted), [](double x) { return std::isfinite(x); });
    if (sorted.empty())
        return std::nullopt;
    std::ranges::sort(sorted);
    const std::size_t middle = sorted.size() / 2;
    return sorted.size() % 2 == 1 ? sorted[middle] : (sorted[middle - 1] + sorted[middle]) / 2.0;
}

int skillFromTest(int seriesSkill, const TestLap& lap) {
    return followingSkill(seriesSkill, same(lap.best, lap.aim)
                                           ? lap.skill
                                           : skillForLap(lap.best, lap.aim, lap.skill, lap.pace, lap.base));
}

int skillFromRace(int seriesSkill, int skill, double pace, const RacePace& laps) {
    std::optional<double> target;
    if (isTime(laps.player) && isTime(laps.field))
        target = same(*laps.player, *laps.field) ? skill
                                                 : skillForLap(*laps.player, *laps.field, skill, pace, 1.0);
    const int from = followingSkill(seriesSkill, skill);
    if (isTime(laps.playerQualifying) && isTime(laps.fieldQualifying) &&
        !same(*laps.playerQualifying, *laps.fieldQualifying))
        target = std::max(target.value_or(from), skillForLap(*laps.playerQualifying, *laps.fieldQualifying,
                                                             skill, pace, laps.qualifyingBase));
    if (!target)
        return from;
    return followingSkill(seriesSkill,
                          std::clamp(followingSkill(seriesSkill, *target), from - kMostDown, from + kMostUp));
}

} // namespace lcd::career
