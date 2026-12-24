#pragma once

#include "content/model.hpp"
#include "sim/mesh_ground.hpp"

#include <string>
#include <vector>

namespace lcd {

/// The web's `fitVisualRoad`: a converted circuit's drawn road (`Track_Model`) laid onto its fitted ground,
/// so that what is seen follows the colliders and the wheels sit on it. With the circuit's road materials,
/// the asphalt is laid on the ground and every other layer moves as the asphalt next to it moved (paint over
/// a large asphalt triangle as that triangle moved), blending into being laid on the ground 2-4 m away;
/// without them, or away from the asphalt, each vertex is laid on the ground, decals and grooves 2 mm above
/// it. Grass and what the converter shaped already
/// (`keepShape`) stay as built. Only vertices within 0.32 m of the ground move.
///
/// Marks what lies on the ground (`Node::onGround`), which throws no shadow: a mesh laid on it nearly whole,
/// or in a road material with ground under most of it, that ends nowhere more than 8 cm over the ground and
/// has nothing on it that stands up.
///
/// Before the model is made ready for drawing (`prepareCircuitModel`), as the web fits it before its cuts.
/// @param ground the model's own, fitted (`modelGroundLayers`)
void fitVisualRoad(Model& model, MeshGround& ground, const std::vector<std::string>& roadMaterials);

} // namespace lcd
