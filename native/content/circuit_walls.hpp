#pragma once

#include "content/model.hpp"
#include "sim/track.hpp"
#include "sim/walls.hpp"

#include <string>
#include <vector>

namespace lcd {

/// The triangles of a circuit model's barriers as the web's `TrackWallQuery.fromTrackRoot` finds them, in the world:
/// every object tagged `collider: "wall"` or named `Track_Collider_Wall…`, and the drawn barriers that `mesh`
/// names (a mesh's name, or its exported parts `<name>_chunkN`): its `barrierMeshes` whole, and those of its
/// `barrierAreas` where a triangle's middle lies in the area
std::vector<WallTriangle> wallTriangles(const Model& model, const TrackMesh& mesh);

/// A circuit model's walls as the web's `TrackWallQuery.fromTrackRoot` reads them in `trackColliders`: its drawn
/// barriers' faces toward the lap's centreline, its colliders' faces across its pit lane left out. Without the pit
/// road's edges and with the walls no one sees from it: `circuitColliders` (pit_road.hpp) adds those
Walls circuitWalls(const Model& model, const Track& track);

/// Whether a face at (x, z) whose level normal is (nx, nz) faces the lap's centreline, within 60° (`roadFacing`)
bool facesRoad(const Track& track, double x, double z, double nx, double nz);

} // namespace lcd
