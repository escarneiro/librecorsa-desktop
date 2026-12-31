#pragma once

// The engine loops built into the program (car_sound_files.hpp's `bundledLoops`): where each is heard over
// the revs

#include "core/jsmath.hpp"

#include <array>
#include <cmath>
#include <numbers>

namespace lcd {

/// Its revs: recorded at, loudest at, and how far either side it is heard
struct BundledLoop {
    double baseRpm;
    double centerRpm;
    double widthRpm;
    bool overrun;
};
constexpr std::array<BundledLoop, 5> kBundledLoops{{
    {7080.0, 5600.0, 3400.0, false},
    {9000.0, 8600.0, 3200.0, false},
    {10920.0, 11000.0, 2800.0, false},
    {12600.0, 13200.0, 3000.0, false},
    {8760.0, 9500.0, 5500.0, true},
}};
/// The engine is heard within these, whatever its own revs
constexpr double kBundledLowest = 4000.0;
constexpr double kBundledHighest = 15000.0;

/// How much of it there is at these revs, 0 to 1: a raised cosine, equal power
inline double bundledShare(const BundledLoop& loop, double rpm) {
    const double off = std::abs(rpm - loop.centerRpm) / loop.widthRpm;
    return off < 1.0 ? js::pow(js::cos(off * std::numbers::pi * 0.5), 1.35) : 0.0;
}

/// And of the overrun's, by the revs, with the throttle shut
inline double overrunShare(double rpm) {
    return js::min(1.0, js::max(0.15, (rpm - 5000.0) / 7000.0));
}

constexpr double kBundledLevel = 0.42;
constexpr double kOverrunLevel = 0.34;

} // namespace lcd
