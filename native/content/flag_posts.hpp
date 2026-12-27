#pragma once

#include "content/marshal_stations.hpp"

#include <vector>

/// Where the flags are shown beside the road (the web's `flag-panels.ts`): on the marshal lights of the circuit's
/// own model, else on panels at its marshal posts, or along the lap
namespace lcd {

struct FlagPost {
    /// Of the road beside it (m)
    double s = 0.0;
    bool right = false;
    /// The model's own light, drawn over it a little before its glass; empty for a panel
    std::vector<Triangle> light;
    /// A panel's pole on the ground, and towards the cars that come (rad about the vertical)
    Vector3 foot;
    double yaw = 0.0;
};

/// @param model made ready to draw (prepareCircuitModel)
/// @param ground the model's own, or none, and no panels along the lap
std::vector<FlagPost> placeFlagPosts(const Model& model, const Track& track, Ground* ground);

} // namespace lcd
