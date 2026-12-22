#pragma once

#include "content/model.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/pit_lane.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace lcd {

/// What the web's `trackColliders` adds to a circuit with a model's ground and a pit lane (track-colliders.ts)
struct PitRoad {
    /// The pit road as drawn, as ground that overrides the bands under or over it (`buildPitRoad`): its
    /// `Track_Surface_Pitlane_Road`, `_Verge` and the two `_Margin` layers (run-off, then grass), those it has
    std::vector<GroundLayer> road;
    /// Ground over the holes across the lane and its box strip, where there is no other (`buildPitLaneGround`)
    std::optional<GroundLayer> bridge;
    /// Walls where the pit ground ends in a drop-off (`Track_Collider_Wall_PitEdge`): three corners a triangle
    std::vector<Vector3> edges;
    /// The model's wall colliders that stand on the pit road with nothing drawn along them (`invisiblePitWalls`):
    /// their ends in 1/50 m, as the web's keys
    std::set<std::array<double, 4>> unseen;
};

/// The pit road of a circuit's model on its ground (`ground`, as the model's own layers make it) beside the lane, with
/// the model's walls (`own`, without the pit road's) to keep the margin by the lap behind them
PitRoad pitRoadOf(const Model& model, const Track& track, const PitLane& lane, MeshGround& ground, const Walls& own);

/// A circuit's colliders as `trackColliders` builds them, before the model is fitted or made ready
struct CircuitColliders {
    /// None without a road collider: the cars stay on the ground of the samples
    std::shared_ptr<MeshGround> ground;
    std::shared_ptr<const Walls> walls;
};

/// Its ground (the circuit's own surface table, fitted when it asks for `conformSurfaces`) and walls, with the
/// pit road's ground and edges added and the walls no one sees from it left out
CircuitColliders circuitColliders(const Model& model, const Track& track);

} // namespace lcd
