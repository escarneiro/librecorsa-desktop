#pragma once

#include "sim/ground.hpp"
#include "sim/track.hpp"

#include <vector>

namespace lcd {

/// Where the road under a circuit model's colliders really ends each side, as the autopilot takes it (the web's
/// `AutopilotEdges`): for every even piece of the lap of about 5 m
struct AutopilotEdges {
    /// Road either side of the centreline (m): left and right
    std::vector<float> left;
    std::vector<float> right;
    /// How far a flat kerb runs on past the circuit's width, without a lip on the way (m, 0 where there is none).
    /// For a line out onto the kerbs, which comes with the computer drivers (milestone 8).
    std::vector<float> leftKerb;
    std::vector<float> rightKerb;

    /// The piece at `s` metres along the lap
    std::size_t at(double s, double length) const;
};

/// The web's `autopilotEdges`: out from the centreline to 0.6 m past the circuit's width, the first rise of more than
/// 8 cm beyond the banking's (a lip, a collider that doesn't meet the road) ends the road 0.6 m short of it, never
/// more than 1 m inside the width. Each narrowing holds for 10 m either way.
/// @param ground a circuit model's (`MeshGround`)
AutopilotEdges autopilotEdges(const Track& track, Ground& ground);

} // namespace lcd
