#include "hud/field_rows.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/mfd_sheets.hpp"
#include "hud/race_tables.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace lcd::hud {

namespace {

using Standing = RaceState::Standing;
using Phase = RaceState::Phase;

/// A gap's change under this is none (s)
constexpr double kSteady = 0.05;

} // namespace

std::vector<FieldRow> fieldRows(const RaceState& race) {
    const auto me = std::ranges::find(race.order, true, &Standing::player);
    const bool grid = race.phase == Phase::Lights;
    std::optional<double> fastest;
    std::size_t holder = race.order.size();
    for (std::size_t i = 0; i < race.order.size(); i++) {
        const std::optional<double>& best = race.order[i].best;
        if (best && *best > 0.0 && (!fastest || *best < *fastest)) {
            fastest = best;
            holder = i;
        }
    }
    std::vector<FieldRow> out;
    for (std::size_t i = 0; i < race.order.size(); i++) {
        const Standing& it = race.order[i];
        FieldRow row;
        row.car = it.car;
        row.position = static_cast<int>(i) + 1;
        row.player = it.player;
        row.out = it.out;
        row.disqualified = it.disqualified;
        row.finished = it.finished;
        row.penalty = it.penalty;
        row.tyres = it.tyres;
        row.inPits = it.inPits;
        row.stops = it.stops;
        row.toLeader = formatGap(it.gap, true);
        row.interval = formatGap(it.interval.value_or(it.gap), true);
        row.last = formatLapTime(it.last);
        row.best = formatLapTime(it.best);
        row.fastest = i == holder;
        row.fastestNow = row.fastest && it.last && *it.last != 0.0 && it.last == it.best;
        if (me != race.order.end() && !it.player) {
            const auto mine = static_cast<std::size_t>(me - race.order.begin());
            const bool before = i + 1 == mine;
            const bool after = i == mine + 1;
            row.side = before ? 1 : after ? -1 : 0;
            const std::optional<Split>& near = before ? race.splits.ahead : race.splits.behind;
            const Split* split = (before || after) && near && near->car == it.car ? &*near : nullptr;
            const double gap = split != nullptr ? (before ? split->gap : -split->gap) : me->gap - it.gap;
            row.ahead = gap > 0.0;
            if (!grid) {
                row.gap = formatGap(gap, true);
                if (split != nullptr && split->grew) {
                    row.change = js::toFixed(std::abs(*split->grew), 2);
                    if (std::abs(*split->grew) >= kSteady)
                        row.trend = (*split->grew < 0.0) == row.ahead ? 1 : -1;
                }
            }
        }
        out.push_back(std::move(row));
    }
    return out;
}

std::vector<std::size_t> leadersAndPlayer(std::size_t count, std::size_t me, std::size_t rows) {
    std::vector<std::size_t> out;
    if (count <= rows || rows < 3) {
        for (std::size_t i = 0; i < std::min(count, rows); i++)
            out.push_back(i);
        return out;
    }
    const std::size_t span = rows - 1;
    const std::size_t above = (span - 1) / 2;
    const std::size_t start = std::min(std::max<std::size_t>(1, me > above ? me - above : 0), count - span);
    out.push_back(0);
    for (std::size_t i = start; i < start + span; i++)
        out.push_back(i);
    return out;
}

std::size_t roundThePlayer(std::size_t count, std::size_t me, std::size_t rows) {
    if (count <= rows)
        return 0;
    const std::size_t above = rows / 2;
    return std::min(me > above ? me - above : 0, count - rows);
}

std::vector<RoadRow> roadWindow(const RaceState& race, double lapLength, std::optional<double> lap,
                                std::size_t rows) {
    if (rows == 0)
        return {};
    std::vector<RoadRow> cars = roadRows(race, lapLength, lap, rows - 1);
    if (cars.empty()) {
        // Alone there
        const auto own = std::ranges::find(race.order, true, &Standing::player);
        if (own != race.order.end()) {
            RoadRow& row = cars.emplace_back();
            row.car = own->car;
            row.player = true;
            row.position = static_cast<int>(own - race.order.begin()) + 1;
        }
        return cars;
    }
    const auto me = std::ranges::find(cars, true, &RoadRow::player);
    const std::size_t from = roundThePlayer(cars.size(), static_cast<std::size_t>(me - cars.begin()), rows);
    cars.erase(cars.begin(), cars.begin() + static_cast<std::ptrdiff_t>(from));
    cars.resize(std::min(cars.size(), rows));
    return cars;
}

RaceFlag raceFlag(const RaceState& race) {
    using Flag = RaceHeader::Flag;
    using Kind = RaceFlag::Kind;
    switch (raceHeader(race).flag) {
    case Flag::None:
        return {Kind::Grid, "Grid"};
    case Flag::Disqualified:
        return {Kind::Out, "Disqualified"};
    case Flag::Retired:
        return {Kind::Out, "Retired"};
    case Flag::Finish:
        return {Kind::Finished, "Finished"};
    case Flag::SafetyCar:
        return {Kind::Caution, race.safetyCar->ending ? "VSC ending" : "VSC"};
    case Flag::DoubleYellow:
        return {Kind::Caution, "Double yellow"};
    case Flag::Yellow:
        return {Kind::Caution, "Yellow"};
    case Flag::Blue:
        return {Kind::Blue, "Blue flag"};
    case Flag::FinalLap:
        return {Kind::LastLap, "Final lap"};
    case Flag::Green:
        break;
    }
    return {Kind::Green, "Green"};
}

std::array<SectorRead, 3> sectorReads(const BladeInputs& t,
                                      const std::array<std::optional<double>, 3>& startBests) {
    std::array<SectorRead, 3> out;
    double before = 0.0;
    bool timed = true;
    for (std::size_t i = 0; i < 3; i++) {
        SectorRead& read = out[i];
        const double ms = t.sectorTimesMs[i];
        const int number = static_cast<int>(i) + 1;
        read.time = kNoTime;
        if (!t.outLap && number < t.currentSector && ms > 0.0) {
            before += ms;
            const std::optional<double>& best = startBests[i];
            const bool known = best && *best > 0.0;
            read.state = SectorRead::State::Done;
            read.time = formatSectorTime(ms);
            if (known)
                read.delta = formatDeltaFit((ms - *best) / 1000.0);
            read.mark = known && ms > *best + 0.5 ? Tone::Caution : t.race ? Tone::Gain : Tone::Best;
            continue;
        }
        // The one that runs has what the clock has over the ones before
        if (!t.outLap && number == t.currentSector && timed) {
            read.state = SectorRead::State::Running;
            read.time = formatSectorTime(js::max(0.0, lapClockMs(t.currentLapTimeMs, t.outLap) - before));
        }
        timed = false;
    }
    return out;
}

std::optional<double> FuelSheet::marginLaps() const {
    return laps && toGo ? std::optional(*laps - *toGo) : std::nullopt;
}

std::optional<double> FuelSheet::marginKg() const {
    return perLap && toGo ? std::optional(fuel - *perLap * *toGo) : std::nullopt;
}

FuelSheet fuelSheet(double fuel, std::optional<double> perLap, double startFuel, const RaceState* race,
                    double progress) {
    FuelSheet out;
    out.fuel = fuel;
    out.perLap = perLap;
    out.laps = fuelLapsLeft(fuel, perLap);
    if (race != nullptr && race->laps && *race->laps != 0 && race->phase != Phase::Finished)
        out.toGo = js::max(0.0, *race->laps - (std::max(1, race->lap) - 1 + progress));
    out.used = js::max(0.0, startFuel - fuel);
    out.share = startFuel > 0.0 ? js::max(0.0, js::min(1.0, fuel / startFuel)) : 0.0;
    out.low = out.laps && *out.laps < out.toGo.value_or(2.0);
    return out;
}

std::array<TyreSheet, kWheels> tyreSheets(const std::array<TyreReading, kWheels>& tyres,
                                          const std::array<double, 2>& window,
                                          const std::array<bool, kWheels>& flat, TemperatureUnit temperature,
                                          PressureUnit pressure) {
    const auto bare = [temperature](double celsius) {
        const std::string out = formatTemperature(celsius, temperature);
        return out.substr(0, out.size() - std::string_view("°").size());
    };
    std::array<TyreSheet, kWheels> out;
    for (std::size_t i = 0; i < kWheels; i++) {
        const TyreReading& tyre = tyres[i];
        TyreSheet& sheet = out[i];
        sheet.temperature = formatTemperature(tyre.temp, temperature);
        sheet.outside = tyre.temp > window[1]   ? tyre.temp - window[1]
                        : tyre.temp < window[0] ? tyre.temp - window[0]
                                                : 0.0;
        for (std::size_t k = 0; k < 3; k++) {
            const double warm = tyre.bands[k];
            sheet.strips[k] = {.temperature = bare(warm),
                               .heat = tyreHeatColour(warm, window),
                               .level = warm < window[0]          ? 0
                                        : warm <= window[1]       ? 1
                                        : warm < window[1] + 10.0 ? 2
                                                                  : 3};
        }
        sheet.pressure = formatPressure(tyre.psi, pressure);
        sheet.offset = formatPressureDelta(tyre.psi - tyre.bestPsi, pressure);
        sheet.offsetGood = std::abs(tyre.psi - tyre.bestPsi) <= 0.5;
        sheet.brake = formatTemperature(tyre.brake, temperature);
        sheet.glow = brakeGlowColour(tyre.brake);
        sheet.life = js::round(js::max(0.0, 100.0 - tyre.wearPct));
        sheet.flat = flat[i];
        sheet.condition = tyre.graining >= kConditionShown     ? "Grain"
                          : tyre.blistering >= kConditionShown ? "Blister"
                          : tyre.flatSpot >= kConditionShown   ? "Flat"
                          : tyre.dirt >= kConditionShown       ? "Dirt"
                                                               : "";
    }
    return out;
}

ConditionLine conditionLine(const std::optional<DamageReading>& damage) {
    constexpr double kMinor = 0.1;
    constexpr double kHeavy = 0.4;
    if (!damage)
        return {"No damage", Tone::Slate};
    if (damage->out)
        return {"Out", Tone::Loss};
    if (damage->anyPunctured())
        return {"Puncture", Tone::Loss};
    const std::array<std::pair<const char*, double>, 5> parts{
        {{"Front", damage->front},
         {"Rear", damage->rear},
         {"Left", damage->left},
         {"Right", damage->right},
         {"Suspension", std::ranges::max(damage->suspension)}}};
    // The first of those that are as bad
    const auto& [part, level] =
        *std::ranges::max_element(parts, {}, [](const auto& one) { return one.second; });
    if (level < kMinor)
        return {"No damage", Tone::Slate};
    return {std::string(part) + (level >= kHeavy ? " · Heavy" : " · Minor"),
            level >= kHeavy ? Tone::Loss : Tone::Caution};
}

} // namespace lcd::hud
