// Derived from TinyPedal by s-victor and contributors (https://github.com/TinyPedal/TinyPedal), Copyright (C)
// 2022-2026 TinyPedal developers, by way of LibreCorsa's own version of it. This file stays under the GNU
// General Public License v3 or later; section 13 of it lets the file be combined with this program's
// AGPL-3.0 code. The notice and the licence are in THIRD_PARTY_NOTICES.md.
//
// Modified 28 December 2026 for librecorsa-desktop: rewritten from TypeScript to C++.
#pragma once

#include "sim/pit_stop.hpp"
#include "sim/race.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// What the web version's TinyPedal layout works out for itself (`tinypedal-data.ts`): its colours for
/// temperatures, wear and damage, the rev counter's zones, the fuel's sums and the row of flags. Colours are
/// 0xrrggbb. UTF-8.
namespace lcd::hud::tiny {

/// A cell's colour and what is written on it
struct Cell {
    std::uint32_t fill = 0x222222;
    std::uint32_t ink = 0xaaaaaa;

    bool operator==(const Cell&) const = default;
};
/// From blue over green, in the middle of the window, to red (°C)
Cell tyreCell(double temperature, const std::array<double, 2>& window);
/// The same, 400 °C in the middle
Cell brakeCell(double temperature);

enum class Zone { Normal, Safe, Redline, Over };
struct Revs {
    /// Of the bar, 0 to 1
    double share = 0.0;
    Zone zone = Zone::Normal;

    bool operator==(const Revs&) const = default;
};
/// @param range the first rev light, and all of them
Revs revs(double rpm, const std::array<double, 2>& range);

/// The delta's bar about its middle
struct DeltaBar {
    bool known = false;
    /// It grows to the left
    bool gain = true;
    // Of the whole width (%)
    double from = 50.0;
    double width = 0.0;

    bool operator==(const DeltaBar&) const = default;
};
/// @param range at the bar's ends (s)
DeltaBar deltaBar(std::optional<double> delta, double range = 2.0);

struct Fuel {
    // kg
    double left = 0.0;
    std::optional<double> perLap{};
    std::optional<double> laps{};
    std::optional<double> minutes{};
    // Of a race over laps (kg): left at its end, less than 0 when it won't do, and missing for it
    std::optional<double> atEnd{};
    std::optional<double> missing{};
    /// Of the bar, 0 to 1: now, and at the start
    double share = 0.0;
    double startShare = 0.0;
    bool low = false;

    bool operator==(const Fuel&) const = default;
};
/// @param lap the best, or the last (ms)
/// @param progress of the lap, 0 to 1
Fuel fuel(double left, std::optional<double> perLap, double atStart, std::optional<double> lap,
          const RaceState* race, double progress);

/// How much the worst wheel locks under braking, and spins under power, 0 to 1
struct Slips {
    double lock = 0.0;
    double spin = 0.0;

    bool operator==(const Slips&) const = default;
};
Slips slips(const std::array<double, 4>& ratios, double throttle, double brake, double speedKmh);

struct Compound {
    char letter = 'M';
    std::uint32_t colour = 0xcccccc;

    bool operator==(const Compound&) const = default;
};
Compound compound(CompoundSlot tyres);

/// @param severity 0 to 1
std::uint32_t damageColour(double severity, bool flat = false);
/// @param offset from the best pressure (psi)
std::uint32_t pressureColour(double offset);
/// Each wheel's share of the car's weight on the road (%)
std::array<double, 4> loadShares(const std::array<double, 4>& loads);

/// A block of the row of flags
struct Flag {
    std::string word;
    std::uint32_t fill = 0;

    bool operator==(const Flag&) const = default;
};
/// The most urgent first, three at most
/// @param pit, race nullptr without one
std::vector<Flag> flags(const PitReading* pit, const RaceState* race, double speedKmh, bool lowFuel);

/// A stop asked for, or under way
struct PitEstimate {
    std::string box;
    bool active = false;
    std::string stop;
    Compound next;

    bool operator==(const PitEstimate&) const = default;
};
PitEstimate pitEstimate(const PitReading& pit);

} // namespace lcd::hud::tiny
