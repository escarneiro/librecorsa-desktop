#include "hud/mfd_sheets.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/hud_format.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd::hud {

namespace {

constexpr std::size_t kKept = 12;
constexpr std::size_t kShown = 9;
/// The wear a lap is the mean of so many
constexpr std::size_t kMeanOf = 3;
/// Seen from here on, the first lap counts in full (ms)
constexpr double kFromTheStart = 1000.0;
constexpr const char* kUnknown = "--";
constexpr const char* kMinus = "\u2212";
constexpr std::array kCorners{"Front left", "Front right", "Rear left", "Rear right"};

double lifeOf(const TyreReading& tyre) {
    return js::max(0.0, 100.0 - tyre.wearPct);
}

/// `formatTempDelta`
std::string warmer(double celsius, TemperatureUnit unit) {
    const double v = js::round(unit == TemperatureUnit::Fahrenheit ? celsius * 9.0 / 5.0 : celsius);
    return (v > 0.0 ? "+" : v < 0.0 ? kMinus : "") + js::text(std::abs(v)) + "\u00b0";
}

} // namespace

bool LapHistory::update(const LapTimes& times, double meanWearPct, std::uint64_t runId) {
    bool changed = false;
    if (!lap_) {
        if (times.now < kFromTheStart)
            wearAtStart_ = meanWearPct;
    } else if (runId != runId_) {
        changed = !laps_.empty();
        laps_.clear();
        completed_ = 0;
        wearAtStart_ = meanWearPct;
    } else if (times.lap == *lap_ + 1 && times.last) {
        LapRecord lap;
        lap.lap = ++completed_;
        lap.timeMs = *times.last;
        const double s1 = js::max(0.0, times.sectors[0]);
        const double s2 = js::max(0.0, times.sectors[1]);
        lap.sectorsMs = {s1, s2, s1 > 0.0 && s2 > 0.0 ? js::max(0.0, lap.timeMs - s1 - s2) : 0.0};
        lap.valid = times.lastCounts;
        lap.wearPct = wearAtStart_ ? js::max(0.0, meanWearPct - *wearAtStart_)
                                   : std::numeric_limits<double>::quiet_NaN();
        laps_.push_back(lap);
        if (laps_.size() > kKept)
            laps_.erase(laps_.begin());
        wearAtStart_ = meanWearPct;
        changed = true;
    } else if (times.lap != *lap_) {
        wearAtStart_ = meanWearPct;
    }
    lap_ = times.lap;
    runId_ = runId;
    return changed;
}

std::string formatSectorTime(double ms) {
    return std::isfinite(ms) && ms > 0.0 ? js::toFixed(ms / 1000.0, 3) : "--.---";
}

std::string lapsText(std::size_t count) {
    return std::to_string(count) + (count == 1 ? " lap" : " laps");
}

LapsSheet lapsSheet(const std::vector<LapRecord>& laps) {
    LapsSheet out;
    std::optional<double> best;
    std::array<std::optional<double>, 3> bestSectors;
    for (const LapRecord& lap : laps) {
        if (!lap.valid)
            continue;
        if (!best || lap.timeMs < *best)
            best = lap.timeMs;
        for (std::size_t i = 0; i < 3; i++)
            if (lap.sectorsMs[i] > 0.0 && (!bestSectors[i] || lap.sectorsMs[i] < *bestSectors[i]))
                bestSectors[i] = lap.sectorsMs[i];
    }
    for (std::size_t back = 0; back < std::min(kShown, laps.size()); back++) {
        const LapRecord& lap = laps[laps.size() - 1 - back];
        LapsSheet::Row row{.lap = lap.lap,
                           .time = formatLapTime(lap.timeMs),
                           .sectors = {},
                           .valid = lap.valid,
                           .best = lap.valid && lap.timeMs == best,
                           .bestSectors = {}};
        for (std::size_t i = 0; i < 3; i++) {
            const double ms = lap.sectorsMs[i];
            row.sectors[i] = ms > 0.0 ? formatSectorTime(ms) : kUnknown;
            row.bestSectors[i] = lap.valid && ms > 0.0 && ms == bestSectors[i];
        }
        out.rows.push_back(std::move(row));
    }
    if (best)
        out.best = "Best " + formatLapTime(best);
    out.count = lapsText(laps.size());
    return out;
}

TyresSheet tyresSheet(const std::array<TyreReading, kWheels>& tyres, const std::array<double, 2>& window,
                      const std::vector<LapRecord>& laps, TemperatureUnit unit) {
    TyresSheet out;
    out.window =
        "Window " + formatTemperature(window[0], unit) + "\u2013" + formatTemperature(window[1], unit);
    double wear = 0.0;
    std::size_t of = 0;
    // The first of them is added first, as there
    std::array<double, kMeanOf> newest{};
    for (std::size_t i = laps.size(); i > 0 && of < kMeanOf; i--)
        if (std::isfinite(laps[i - 1].wearPct))
            newest[of++] = laps[i - 1].wearPct;
    for (std::size_t i = of; i > 0; i--)
        wear += newest[i - 1];
    if (of > 0)
        out.window += " \u00b7 wear " + js::toFixed(wear / static_cast<double>(of), 1) + "%/lap";

    std::size_t hottest = kWheels;
    double over = 0.0;
    double least = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < kWheels; i++) {
        const TyreReading& tyre = tyres[i];
        const double life = lifeOf(tyre);
        least = js::min(least, life);
        if (const double hot = tyre.temp - window[1]; hot > over) {
            over = hot;
            hottest = i;
        }
        TyresSheet::Corner& corner = out.corners[i];
        corner.tread = js::text(js::round(life)) + "% tread";
        corner.brakes = "brakes " + formatTemperature(tyre.brake, unit);
        double worst = 0.0;
        for (const auto& [condition, level] : {std::pair{TyreCondition::Grain, tyre.graining},
                                               {TyreCondition::Blister, tyre.blistering},
                                               {TyreCondition::FlatSpot, tyre.flatSpot},
                                               {TyreCondition::Dirt, tyre.dirt}})
            if (level >= kConditionShown && level > worst) {
                worst = level;
                corner.worst = condition;
            }
    }
    out.tooHot = hottest < kWheels;
    out.heat = out.tooHot ? std::string(kCorners[hottest]) + " " + warmer(over, unit) + " hot"
                          : std::string("All four in the window");
    out.treadLeft = js::text(js::round(least)) + "% tread left";
    return out;
}

std::string tyresSummary(const std::array<TyreReading, kWheels>& tyres, TemperatureUnit unit) {
    double low = std::numeric_limits<double>::infinity();
    double high = -low;
    double worn = -low;
    for (const TyreReading& tyre : tyres) {
        low = js::min(low, tyre.temp);
        high = js::max(high, tyre.temp);
        worn = js::max(worn, tyre.wearPct);
    }
    return formatTemperature(low, unit) + "\u2013" + formatTemperature(high, unit, true) + " \u00b7 " +
           js::text(js::round(100.0 - worn)) + "%";
}

} // namespace lcd::hud
