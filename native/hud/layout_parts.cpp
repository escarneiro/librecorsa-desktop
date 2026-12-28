#include "hud/layout_parts.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/race_tables.hpp"
#include "sim/rev_range.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace lcd::hud {

namespace {

using Standing = RaceState::Standing;
using Phase = RaceState::Phase;

/// A lap where none was driven yet (ms)
constexpr double kUsualLap = 95000.0;
/// A gap's change under this is none (s)
constexpr double kSteady = 0.05;

Tone lightTone(RevLedBand band) {
    switch (band) {
    case RevLedBand::Green:
        return Tone::Green;
    case RevLedBand::Yellow:
        return Tone::Yellow;
    case RevLedBand::Red:
        return Tone::Red;
    case RevLedBand::Shift:
        break;
    }
    return Tone::Shift;
}

std::string twoDigits(double v) {
    std::string out = js::text(v);
    return out.size() < 2 ? "0" + out : out;
}

} // namespace

std::vector<std::optional<Tone>> revStrip(double rpm, const std::array<double, 2>& range, int count) {
    const RevLeds leds = revLeds(rpm, range, count);
    std::vector<std::optional<Tone>> out(static_cast<std::size_t>(count));
    for (int i = 0; i < count; i++) {
        if (leds.atShift)
            out[static_cast<std::size_t>(i)] = Tone::Shift;
        else if (i < leds.lit)
            out[static_cast<std::size_t>(i)] = lightTone(revLedBand(i, count));
    }
    return out;
}

std::string spacedRevs(double rpm) {
    const double r = js::max(0.0, js::round(rpm));
    if (!(r >= 1000.0))
        return js::text(r);
    std::string rest = js::text(std::fmod(r, 1000.0));
    rest.insert(0, 3 - std::min<std::size_t>(3, rest.size()), '0');
    return js::text(std::floor(r / 1000.0)) + " " + rest;
}

double revDial(double rpm, double full) {
    constexpr double kShiftAt = 0.9;
    return js::min(1.0, js::max(0.0, rpm / js::max(1.0, full) * kShiftAt));
}

std::string sessionClock(double seconds) {
    const double s = js::max(0.0, std::floor(std::isfinite(seconds) ? seconds : 0.0));
    const double hours = std::floor(s / 3600.0);
    const std::string rest =
        twoDigits(std::floor(std::fmod(s, 3600.0) / 60.0)) + ":" + twoDigits(std::fmod(s, 60.0));
    return hours > 0.0 ? js::text(hours) + ":" + rest : rest;
}

SessionStrip sessionStrip(const RaceState* race, double seconds, std::string_view lap) {
    SessionStrip out;
    out.clock = sessionClock(seconds);
    if (race == nullptr) {
        out.lap = lap;
        return out;
    }
    using Flag = RaceHeader::Flag;
    const RaceHeader header = raceHeader(*race);
    out.lastLap = header.lastLap;
    out.chequered = header.flag == Flag::Finish || header.lastLap;
    const auto say = [&out](const char* flag, Tone tone) {
        out.flag = flag;
        out.tone = tone;
    };
    // A blue flag isn't told of here; behind it is the green or the last lap's
    switch (header.flag) {
    case Flag::Disqualified:
        say("Disqualified", Tone::Loss);
        break;
    case Flag::Retired:
        say("Retired", Tone::Loss);
        break;
    case Flag::Finish:
        say("Finished", Tone::Chalk);
        break;
    case Flag::SafetyCar:
        say(race->safetyCar->ending ? "VSC ending" : "VSC", Tone::Caution);
        break;
    case Flag::DoubleYellow:
        say("Double yellow", Tone::Caution);
        break;
    case Flag::Yellow:
        say("Yellow", Tone::Caution);
        break;
    default:
        if (header.lastLap)
            say("Final lap", Tone::Chalk);
        else
            say("Green", Tone::Gain);
    }
    if (const auto left = raceClock(*race))
        out.lap = *left;
    else
        out.lap =
            "Lap " + std::to_string(race->lap) + (race->laps ? " / " + std::to_string(*race->laps) : "");
    return out;
}

std::vector<RoadRow> roadRows(const RaceState& race, double lapLength, std::optional<double> lap,
                              std::size_t each) {
    const auto me = std::ranges::find(race.order, true, &Standing::player);
    if (me == race.order.end())
        return {};
    const double seconds = (lap && *lap > 0.0 ? *lap : kUsualLap) / 1000.0;
    struct Near {
        const Standing* it;
        double gap;
        int laps;
    };
    std::vector<Near> ahead;
    std::vector<Near> behind;
    for (const Standing& it : race.order) {
        if (it.player || it.out || it.finished)
            continue;
        // The shorter way round
        double distance = std::fmod(it.s - me->s, lapLength);
        if (distance > lapLength / 2.0)
            distance -= lapLength;
        if (distance <= -lapLength / 2.0)
            distance += lapLength;
        const double gap = distance / lapLength * seconds;
        const double laps = js::round((it.distance - me->distance - distance) / lapLength);
        (gap > 0.0 ? ahead : behind).push_back({&it, gap, static_cast<int>(laps)});
    }
    std::ranges::stable_sort(ahead, {}, &Near::gap);
    std::ranges::stable_sort(behind, std::ranges::greater{}, &Near::gap);
    ahead.resize(std::min(ahead.size(), each));
    behind.resize(std::min(behind.size(), each));
    if (ahead.empty() && behind.empty())
        return {};
    std::ranges::reverse(ahead);
    ahead.push_back({&*me, 0.0, 0});
    ahead.insert(ahead.end(), behind.begin(), behind.end());

    std::vector<RoadRow> out;
    for (const Near& near : ahead) {
        const Standing& it = *near.it;
        RoadRow row;
        row.car = it.car;
        row.player = it.player;
        row.position = static_cast<int>(&it - race.order.data()) + 1;
        if (!it.player && race.phase != Phase::Lights) {
            const Split* split = nullptr;
            bool before = false;
            if (near.laps == 0 && race.splits.ahead && race.splits.ahead->car == it.car) {
                split = &*race.splits.ahead;
                before = true;
            } else if (near.laps == 0 && race.splits.behind && race.splits.behind->car == it.car) {
                split = &*race.splits.behind;
            }
            // On the player's lap the gap is the race's own; of a car laps away, the road's
            const double gap = split != nullptr ? (before ? split->gap : -split->gap)
                               : near.laps == 0 ? me->gap - it.gap
                                                : near.gap;
            row.gap = (gap >= 0.0 ? "+" : "\u2212") + formatGap(gap, true);
            if (split != nullptr && split->grew) {
                row.change = js::toFixed(std::abs(*split->grew), 2);
                if (std::abs(*split->grew) >= kSteady)
                    row.trend = (*split->grew < 0.0) == before ? 1 : -1;
            }
        }
        if (!it.player)
            row.road = (near.gap > 0.0 ? "\u2212" : "+") + formatGap(near.gap, true);
        if (near.laps != 0)
            row.laps = (near.laps > 0 ? "+" : "\u2212") + std::to_string(std::abs(near.laps)) + "L";
        out.push_back(std::move(row));
    }
    return out;
}

std::array<TyreBlock, kWheels> tyreBlocks(const std::array<TyreReading, kWheels>& tyres,
                                          const std::array<double, 2>& window,
                                          const std::array<bool, kWheels>& flat, TemperatureUnit temperature,
                                          PressureUnit pressure) {
    const auto shown = [temperature](double celsius) {
        std::string out = formatTemperature(celsius, temperature);
        return out.substr(0, out.size() - std::string_view("°").size());
    };
    std::array<TyreBlock, kWheels> out;
    for (std::size_t i = 0; i < kWheels; i++) {
        TyreBlock& block = out[i];
        const TyreReading& tyre = tyres[i];
        block.flat = flat[i];
        block.temperature = shown(tyre.temp);
        block.fill = tyreHeatColour(tyre.temp, window);
        block.lightInk = flat[i] || tyre.temp > window[1] + 15.0 || tyre.temp < window[0] - 25.0;
        block.pressure = formatPressure(tyre.psi, pressure);
        block.brake = brakeGlowColour(tyre.brake);
        block.brakeTemperature = shown(tyre.brake);
    }
    return out;
}

} // namespace lcd::hud
