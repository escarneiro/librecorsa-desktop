#pragma once

#include "content/model.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <string>
#include <vector>

namespace lcd {

/// The triangles of a circuit model's barriers as the web's `TrackWallQuery.fromTrackRoot` finds them, in the world:
/// every object tagged `collider: "wall"` or named `Track_Collider_Wall…`, and the drawn barriers `barrierMeshes`
/// names (a mesh's name, or its exported parts `<name>_chunkN`)
std::vector<WallTriangle> wallTriangles(const Model& model, const std::vector<std::string>& barrierMeshes);

/// A circuit model's walls as the web's `trackColliders` builds them for a circuit without a pit road of its own:
/// its drawn barriers' faces toward the lap's centreline, its colliders' faces across its pit lane left out. Read
/// before the model is fitted or made ready, as the web reads them. The pit road's own edges and the walls no one
/// sees from it are step 6.4's
Walls circuitWalls(const Model& model, const Track& track);

/// Whether a face at (x, z) whose level normal is (nx, nz) faces the lap's centreline, within 60° (`roadFacing`)
bool facesRoad(const Track& track, double x, double z, double nx, double nz);

} // namespace lcd
