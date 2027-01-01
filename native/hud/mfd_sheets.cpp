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

bool LapHistory::update(const LapTimes& times, const CarStores& now, std::uint64_t runId) {
    bool changed = false;
    if (!lap_) {
        if (times.now < kFromTheStart)
            atStart_ = now;
    } else if (runId != runId_) {
        changed = !laps_.empty();
        laps_.clear();
        completed_ = 0;
        atStart_ = now;
    } else if (times.lap == *lap_ + 1 && times.last) {
        LapRecord lap;
        lap.lap = ++completed_;
        lap.timeMs = *times.last;
        const double s1 = js::max(0.0, times.sectors[0]);
        const double s2 = js::max(0.0, times.sectors[1]);
        lap.sectorsMs = {s1, s2, s1 > 0.0 && s2 > 0.0 ? js::max(0.0, lap.timeMs - s1 - s2) : 0.0};
        lap.valid = times.lastCounts;
        constexpr double kNotKnown = std::numeric_limits<double>::quiet_NaN();
        lap.wearPct = atStart_ ? js::max(0.0, now.wearPct - atStart_->wearPct) : kNotKnown;
        lap.fuel = atStart_ ? js::max(0.0, atStart_->fuel - now.fuel) : kNotKnown;
        lap.charge = atStart_ ? atStart_->charge - now.charge : kNotKnown;
        laps_.push_back(lap);
        if (laps_.size() > kKept)
            laps_.erase(laps_.begin());
        atStart_ = now;
        changed = true;
    } else if (times.lap != *lap_) {
        atStart_ = now;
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

namespace {

/// Of the last three laps that were seen from their start (`fuelStrategy`)
std::optional<double> meanOf(const std::vector<LapRecord>& laps, double LapRecord::* what) {
    std::array<double, kMeanOf> newest{};
    std::size_t of = 0;
    for (std::size_t i = laps.size(); i > 0 && of < kMeanOf; i--)
        if (std::isfinite(laps[i - 1].*what))
            newest[of++] = laps[i - 1].*what;
    if (of == 0)
        return std::nullopt;
    double sum = 0.0;
    for (std::size_t i = of; i > 0; i--)
        sum += newest[i - 1];
    return sum / static_cast<double>(of);
}

std::string inMegajoules(double joules) {
    return js::toFixed(joules / 1e6, 1) + " MJ";
}

} // namespace

EnergySheet energySheet(const EnergyNow& now, const std::vector<LapRecord>& laps) {
    /// Under this the battery counts as flat (%)
    constexpr double kFlat = 5.0;
    /// And under this a lap has nothing left worth showing (J)
    constexpr double kNone = 50'000.0;
    /// A charge that goes down, not one that stays (% a lap)
    constexpr double kDrains = 0.05;
    constexpr const char* kNothing = "--";
    using Tone = EnergySheet::Tone;
    EnergySheet out;
    const double charge = now.charge.value_or(0.0);
    const std::optional<double> drain = meanOf(laps, &LapRecord::charge);
    const std::optional<double> atFlag =
        drain && now.lapsToGo ? std::optional(charge - *drain * *now.lapsToGo) : std::nullopt;
    const bool lasts = !atFlag || *atFlag >= kFlat;
    std::string flatLap = kNothing;
    if (drain && *drain > kDrains && now.lap > 0)
        flatLap = js::text(now.lap + std::floor(js::max(0.0, charge - kFlat) / *drain));
    const bool drains = drain && *drain > kDrains;
    const std::string lapsOfCharge =
        drains ? js::toFixed(charge / *drain, 1) + " laps of charge" : std::string();

    out.battery = now.charge.has_value();
    if (out.battery) {
        out.charge = charge;
        if (now.toGive) {
            out.toGive = inMegajoules(*now.toGive);
            out.noneToGive = *now.toGive < kNone;
        }
        if (now.toCharge) {
            out.toCharge = inMegajoules(*now.toCharge);
            out.noneToCharge = *now.toCharge < kNone;
            if (now.lapCharge)
                out.chargeLimit = "of " + js::toFixed(*now.lapCharge / 1e6, 1);
        }
        out.mode = now.mode.empty() ? kNothing : now.mode;
        out.drains = drain && *drain > 0.0;
        out.perLap =
            drain ? (*drain > 0.0 ? "\u2212" : "+") + js::toFixed(std::abs(*drain), 1) + "%" : kNothing;
        out.runsFlat = !lasts;
        out.outlook = !drain    ? "after a full lap"
                      : !atFlag ? lapsOfCharge
                      : lasts   ? "\u2248" + js::text(js::round(*atFlag)) + "% at the flag"
                                : "flat \u2248 lap " + flatLap;
    }

    const bool fuelled = now.fuel > 0.01;
    const std::optional<double> perLap = fuelled ? meanOf(laps, &LapRecord::fuel) : std::nullopt;
    const std::optional<double> target = fuelled && now.lapsToGo && *now.lapsToGo > 0.05
                                             ? std::optional(now.fuel / *now.lapsToGo)
                                             : std::nullopt;
    const bool isShort = now.burns && perLap && target && *perLap > *target;
    out.burns = now.burns;
    if (now.burns) {
        out.fuel = js::toFixed(now.fuel, 1) + " kg";
        if (perLap && *perLap > 0.001)
            out.fuelLaps = js::toFixed(now.fuel / *perLap, 1) + " laps";
        out.fuelPerLap = perLap ? js::toFixed(*perLap, 2) : kNothing;
        if (target)
            out.target = "target " + js::toFixed(*target, 2);
    }

    if (isShort) {
        out.foot = "Lift \u00b7 save " + js::toFixed(*perLap - *target, 2) + " kg";
        out.footTone = Tone::Caution;
    } else if (out.battery && !lasts) {
        out.foot = "Runs flat \u2248 lap " + flatLap;
        out.footTone = Tone::Caution;
        out.advice = "Use a lower mode";
    } else if (out.battery && atFlag) {
        out.foot = "Lasts to the flag";
        out.footTone = Tone::Good;
    } else if (now.burns && perLap && now.lapsToGo) {
        out.foot = "Fuel OK";
        out.footTone = Tone::Good;
    } else {
        out.foot = drains ? lapsOfCharge : "Per lap \u00b7 after a full lap";
    }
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
