#pragma once

#include "sim/qualifying.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

/// Qualifying in words (the web's `QualifyingHud.tsx`). UTF-8.
namespace lcd::hud {

/// The pill at the HUD's top centre
struct QualifyingLine {
    /// The time left, "9:41"; on the last lap, whether it is worth finishing
    std::string line;
    /// The best lap that counts
    std::string best;

    bool operator==(const QualifyingLine&) const = default;
};
QualifyingLine qualifyingLine(const QualifyingReading& now);

/// The laps on the grid that it made, the first on it first: that one's time, and how far the others are behind
std::vector<std::string> qualifierLaps(std::span<const std::optional<double>> laps);

} // namespace lcd::hud
