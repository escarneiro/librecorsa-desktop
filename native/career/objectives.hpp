#pragma once

#include "career/career.hpp"

#include <cstdint>
#include <optional>
#include <vector>

/// A season's three aims beside the championship, worth more score
namespace lcd::career {

/// Drawn by the seed, of three different kinds of skill
/// @param qualifying without it none is about the grid
/// @param laps of the whole season
std::vector<Objective> drawObjectives(std::uint32_t seed, int grid, int rounds, bool last, bool qualifying,
                                      int laps);

struct ObjectiveProgress {
    bool done = false;
    /// Out of reach this season
    bool failed = false;
    /// Would be done by the end if it went on so
    bool onPace = false;
    /// A place, a mean or a count; none before the first round
    std::optional<double> value{};

    bool operator==(const ObjectiveProgress&) const = default;
};
ObjectiveProgress progressOf(const Objective& objective, const Season& season);
int objectivesDone(const Season& season);

} // namespace lcd::career
