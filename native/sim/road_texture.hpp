#pragma once

#include "sim/ground.hpp"

#include <string_view>

/// The fine unevenness of a road, too small for a circuit's model (the web's `road-texture.ts`): waves 0.2 to
/// 5 m long, as ISO 8608 describes a smooth road, always the same at the same place. Some circuits are
/// rougher, or have slabs of concrete.
namespace lcd {

/// A circuit's own roughness
struct RoadRoughness;
/// By the circuit's id. Null for an ordinary one.
const RoadRoughness* roadRoughness(std::string_view track);

struct RoadBump {
    /// Over the road's surface (m)
    double height = 0.0;
    // Rise over run
    double slopeX = 0.0;
    double slopeZ = 0.0;
};
/// What a tyre feels at a place: it smooths over the waves shorter than its contact patch
RoadBump roadBump(GroundPoint place, double patchHalfLength, const RoadRoughness* roughness = nullptr);

} // namespace lcd
