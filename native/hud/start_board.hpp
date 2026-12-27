#pragma once

#include "hud/hud_format.hpp"
#include "sim/race.hpp"

#include <array>
#include <optional>
#include <string>

/// A race's start in words and numbers (the web's `StartLights.tsx` and `LaunchCue.tsx`). UTF-8.
namespace lcd::hud {

/// The board over a rolling start, until the green flag
struct RollingBoard {
    /// The limit on its two signs, and in the line
    int limit = 0;
    std::string unit;
    std::string headline;
    std::string line;
    /// The player's speed, to a tenth
    std::string speed;
    FormationGauge gauge;
    /// 3, 2, 1
    std::optional<int> count;
    /// The limiter holds the car
    bool limited = false;

    bool operator==(const RollingBoard&) const = default;
};
/// @param speed km/h
RollingBoard rollingBoard(const Formation& formation, double speed, bool limited, SpeedUnit unit);

/// What to do on the grid before a start by the clutch: each from 0 to 1, and whether it is done
struct LaunchCue {
    double clutch = 0.0;
    bool clutchIn = false;
    double revs = 0.0;
    bool revsUp = false;

    bool operator==(const LaunchCue&) const = default;
};
/// @param clutch the pedal, 1 when it is down
/// @param revs `launchRevs`
LaunchCue launchCue(double clutch, double rpm, const std::array<double, 2>& revs);

/// Why a car is out
std::string outWords(OutReason why);

} // namespace lcd::hud
