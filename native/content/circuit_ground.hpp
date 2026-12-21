#pragma once

#include "content/model.hpp"
#include "sim/mesh_ground.hpp"

#include <optional>
#include <vector>

namespace lcd {

/// The ground of a circuit's model as the web reads it from the model just loaded (`TrackColliderQuery.fromTrackRoot`):
/// the road collider (`Track_Collider_Road`, the last object of that name) first, then every object that names a
/// surface (`surface` in its extras) and isn't a collider, in Three.js's order, each with the triangles of all the
/// meshes under it. Nothing when there is no road collider: the cars stay on the ground of the circuit's samples.
/// Not done here yet: fitting the surfaces to the road (`conformSurfaces`), a circuit's rules for its drawn surfaces.
std::optional<std::vector<GroundLayer>> modelGroundLayers(const Model& model);

} // namespace lcd
