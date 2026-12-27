#pragma once

#include "sim/speed_plan.hpp"
#include "sim/pit_lane.hpp"
#include "sim/track.hpp"

#include <cstddef>
#include <vector>

namespace lcd {

/// The way into the player's pit box (the web's `pit-guide.ts`): off the racing line before the lane leaves the
/// road, down the lane on its centreline, smoothed, and into the box. A point every two metres or so
struct PitGuide {
    std::vector<Vector3> points;
    /// The first point on the lane, and the first of the turn into the box
    std::size_t join = 0;
    std::size_t intoBox = 0;
};

/// @param line the racing line that is drawn for the player's car
PitGuide pitGuide(const Track& track, const PitLane& lane, const PitBox& box, RacingLine line);

} // namespace lcd
