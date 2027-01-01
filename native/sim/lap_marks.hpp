#pragma once

#include <vector>

namespace lcd {

/// Of the player's laps in a race, by number: one for each time it broke the track limits and each trip off
/// the road, and those that the autopilot drove any of
struct LapMarks {
    std::vector<int> strikes{};
    std::vector<int> off{};
    std::vector<int> autopilot{};
};

} // namespace lcd
