#pragma once

#include "content/model.hpp"
#include "sim/track_data.hpp"

#include <array>
#include <string_view>

namespace lcd {

/// Which parts of a circuit's model throw a shadow (`Node::casts`), as the web's scene builder says
/// (`shouldMeshCastShadow` in scene-builder.ts): not those the circuit's file leaves out (`noShadowMeshes`,
/// `noShadowMaterials`); else as the `castShadow` extra of the part or of the nearest node above it says;
/// else, in a converted circuit (`Track_Model`), what is taller than 1.2 m, no decal and doesn't lie on the
/// ground, and in the others what is named as scenery and isn't a surface to drive on.
///
/// After `fitVisualRoad`, which finds what lies on the ground, and before `prepareCircuitModel`, which
/// changes meshes and materials.
void findCircuitCasters(Model& model, const TrackMesh& mesh);

/// In a car everything that isn't see-through does (ported-car-model.ts): glass lets the sun into the cockpit
void findCarCasters(Model& model);

/// How much of the road a car darkens right under itself: across and along it (m), a little more than its
/// floor, by the vehicle model it drives as (CarData::model). The web's sizes for each kind of body
/// (contact-shadow.ts, body-kind.ts)
std::array<double, 2> contactFootprint(std::string_view vehicle);

} // namespace lcd
