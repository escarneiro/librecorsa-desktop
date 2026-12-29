// Derived from TinyPedal (https://github.com/TinyPedal/TinyPedal), Copyright (C) 2022-2026 TinyPedal
// developers, under the GNU General Public License v3 or later. See tiny_pedal.hpp.
#include "hud/tiny_pedal.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/hud_format.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::hud::tiny {

namespace {

/// Of a lap nobody has timed yet (s)
constexpr double kUsualLap = 95.0;

double held(double value, double low, double high) {
    return js::max(low, js::min(high, value));
}

/// @param heat -1 to 1, 0 for the best
Cell cellAt(double heat) {
    struct Stop {
        double from;
        Cell cell;
    };
    static constexpr std::uint32_t kDark = 0x000000;
    static constexpr std::array kStops{
        Stop{-1.0, {0x4444ff, 0xffffff}}, Stop{-0.75, {0x4488ff, kDark}}, Stop{-0.5, {0x44ffff, kDark}},
        Stop{-0.25, {0x44ff88, kDark}},   Stop{0.0, {0x44ff44, kDark}},   Stop{0.25, {0x88ff44, kDark}},
        Stop{0.5, {0xffff44, kDark}},     Stop{0.75, {0xff8844, kDark}},  Stop{1.0, {0xff4444, kDark}}};
    Cell out = kStops.front().cell;
    for (const Stop& stop : kStops)
        if (heat >= stop.from)
            out = stop.cell;
    return out;
}

bool readable(double temperature) {
    return std::isfinite(temperature) && temperature >= -100.0;
}

} // namespace

Cell tyreCell(double temperature, const std::array<double, 2>& window) {
    if (!readable(temperature))
        return {};
    const double middle = (window[0] + window[1]) * 0.5;
    const double half = js::max(18.0, (window[1] - window[0]) * 1.6);
    return cellAt(held((temperature - middle) / half, -1.0, 1.0));
}

Cell brakeCell(double temperature) {
    if (!readable(temperature))
        return {};
    return cellAt(held((temperature - 400.0) / 380.0, -1.0, 1.0));
}

Revs revs(double rpm, const std::array<double, 2>& range) {
    const double high = js::max(1.0, range[1]);
    const double low = js::max(0.0, js::min(range[0], high - 1.0));
    const double done = (rpm - low) / js::max(1.0, high - low);
    return {.share = held(rpm / (high * 1.04), 0.0, 1.0),
            .zone = done >= 1.015  ? Zone::Over
                    : done >= 0.94 ? Zone::Redline
                    : done >= 0.82 ? Zone::Safe
                                   : Zone::Normal};
}

DeltaBar deltaBar(std::optional<double> delta, double range) {
    if (!delta || !std::isfinite(*delta))
        return {};
    const bool gain = *delta <= 0.0;
    const double width = js::min(1.0, std::abs(*delta) / js::max(0.1, range)) * 50.0;
    return {.known = true, .gain = gain, .from = gain ? 50.0 - width : 50.0, .width = width};
}

Fuel fuel(double left, std::optional<double> perLap, double atStart, std::optional<double> lap,
          const RaceState* race, double progress) {
    Fuel out{.left = js::max(0.0, left), .perLap = perLap};
    out.laps = fuelLapsLeft(out.left, perLap);
    if (out.laps)
        out.minutes = *out.laps * (lap && *lap > 0.0 ? *lap / 1000.0 : kUsualLap) / 60.0;
    if (race != nullptr && race->laps && *race->laps > 0 && perLap && *perLap > 0.01) {
        const double toGo = js::max(0.0, *race->laps - race->lap + (1.0 - held(progress, 0.0, 1.0)));
        const double needed = toGo * *perLap;
        out.atEnd = out.left - needed;
        out.missing = js::max(0.0, needed - out.left);
    }
    const double full = js::max(js::max(out.left, atStart), 1.0);
    out.share = held(out.left / full, 0.0, 1.0);
    out.startShare = held(atStart / full, 0.0, 1.0);
    out.low = out.left > 0.0 && (out.laps ? *out.laps <= 2.0 : atStart > 5.0 && out.left < 1.5);
    return out;
}

Slips slips(const std::array<double, 4>& ratios, double throttle, double brake, double speedKmh) {
    if (speedKmh < 8.0)
        return {};
    double lock = 0.0;
    double spin = 0.0;
    for (const double ratio : ratios) {
        if (!std::isfinite(ratio))
            continue;
        lock = js::max(lock, -ratio);
        spin = js::max(spin, ratio);
    }
    return {.lock = brake > 0.05 ? held((lock - 0.08) / 0.45, 0.0, 1.0) : 0.0,
            .spin = throttle > 0.05 ? held((spin - 0.1) / 0.45, 0.0, 1.0) : 0.0};
}

Compound compound(CompoundSlot tyres) {
    switch (tyres) {
    case CompoundSlot::Soft:
        return {'S', 0xff4444};
    case CompoundSlot::Medium:
        return {'M', 0xffee44};
    case CompoundSlot::Hard:
        return {'H', 0xffffff};
    case CompoundSlot::Intermediate:
        return {'I', 0x44ff44};
    case CompoundSlot::Wet:
        return {'W', 0x44aaff};
    }
    return {};
}

std::uint32_t damageColour(double severity, bool flat) {
    if (flat || severity >= 0.85)
        return 0xff00ff;
    if (severity >= 0.55)
        return 0xff2200;
    if (severity >= 0.25)
        return 0xff8800;
    return severity >= 0.05 ? 0xffff00 : 0x44cc00;
}

std::uint32_t pressureColour(double offset) {
    if (!std::isfinite(offset))
        return 0xaaaaaa;
    if (offset < -0.5)
        return 0x66ccff;
    return offset > 0.5 ? 0xff6600 : 0xffffff;
}

std::array<double, 4> loadShares(const std::array<double, 4>& loads) {
    const auto on = [](double load) { return std::isfinite(load) && load > 0.0 ? load : 0.0; };
    const double all = on(loads[0]) + on(loads[1]) + on(loads[2]) + on(loads[3]);
    if (all <= 1.0)
        return {25.0, 25.0, 25.0, 25.0};
    return {on(loads[0]) / all * 100.0, on(loads[1]) / all * 100.0, on(loads[2]) / all * 100.0,
            on(loads[3]) / all * 100.0};
}

std::vector<Flag> flags(const PitReading* pit, const RaceState* race, double speedKmh, bool lowFuel) {
    constexpr std::uint32_t kYellow = 0xffff00;
    std::vector<Flag> out;
    if (pit != nullptr) {
        if (pit->overLimit)
            out.push_back({"Speeding", kYellow});
        else if (pit->limiter)
            out.push_back({"Limit " + js::text(js::round(speedKmh)), 0xff2200});
        if (pit->phase == PitPhase::Box || pit->phase == PitPhase::Servicing)
            out.push_back(
                {"In box" + (pit->left > 0.0 ? " " + js::toFixed(pit->left, 1) + "s" : std::string()),
                 0xdddddd});
        else if (pit->phase == PitPhase::Lane)
            out.push_back({"Pit", 0x22ee22});
    }
    if (race != nullptr) {
        if (race->yellow == Yellow::Double)
            out.push_back({"Dbl yel", kYellow});
        else if (race->yellow == Yellow::Single)
            out.push_back({"Yellow", kYellow});
        else if (race->safetyCar)
            out.push_back({"VSC", kYellow});
        if (race->blue)
            out.push_back({"Blue", 0x00aaff});
    }
    if (lowFuel)
        out.push_back({"Low fuel", 0xee7700});
    if (race != nullptr && std::ranges::any_of(race->order, [](const RaceState::Standing& it) {
            return it.player && it.finished;
        }))
        out.push_back({"Finish", 0xffffff});
    if (out.size() > 3)
        out.resize(3);
    return out;
}

PitEstimate pitEstimate(const PitReading& pit) {
    PitEstimate out;
    const bool called = pit.orders.boxing;
    out.active = called || pit.phase != PitPhase::Track;
    if (pit.phase == PitPhase::Servicing || pit.phase == PitPhase::Box)
        out.box = js::toFixed(pit.left, 1) + "s";
    else if (pit.phase == PitPhase::Lane && pit.toBox)
        out.box = js::text(js::max(0.0, js::round(*pit.toBox))) + "m";
    else
        out.box = called ? "Box" : "Rdy";
    // The crew does both at once, so the longer counts (the web adds them up)
    out.stop = js::toFixed(pit.phase == PitPhase::Servicing ? pit.total
                           : pit.orders.repair              ? pit.repair
                                                            : 0.0,
                           1) +
               "s";
    out.next = compound(pit.orders.compound);
    return out;
}

} // namespace lcd::hud::tiny
