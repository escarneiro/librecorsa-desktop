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
/// `fitted`: the circuit's surfaces are fitted to its road first (`metadata.mesh.conformSurfaces`), as
/// `conformTrackSurfaceColliders` and `clearOffroadOverRoad` do. A circuit's rules for its drawn surfaces
/// (drawn-surfaces.ts) are left out: only hosted circuits have any. `scanRunoff` (`metadata.mesh.scanRunoff`): the
/// off-road bands already lie on the mod's own heights, and the fitting moves only the road collider.
/// `ownGround` (`metadata.mesh.ownGround`): that ground meets the road at its edge, and nothing is cut away over it.
std::optional<std::vector<GroundLayer>> modelGroundLayers(const Model& model, bool fitted = false,
                                                          bool scanRunoff = false, bool ownGround = false);

} // namespace lcd
