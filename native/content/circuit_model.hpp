#pragma once

#include "content/model.hpp"
#include "sim/track_data.hpp"

namespace lcd {

/// What a see-through texture really is, from the alpha of its pixels (the web's `alphaKind` in scan-materials.ts)
enum class AlphaKind { Opaque, Cutout, Soft };

/// Looked at in 128 × 128 pixels, as the web draws it on a canvas in Chromium to read it
AlphaKind alphaKind(const Image& image);

/// Whether the model says that this was done to it when it was built (the web's `isTrackModelsBaked`): `roadFitted`, its
/// drawn road laid on its ground (`fitVisualRoad`), or `seamsFilled` (`fillRoadSeams`). Every `Track_Model` says so
bool isBaked(const Model& model, const char* flag);

/// A circuit's model made ready to draw as the web's scene builder makes it (`loadTrack` in
/// scene-builder.ts): its colliders hidden (`Track_Collider_*`, `Track_Surface_*`: nodes with `collider` or
/// `hidden` extras), the meshes of `cutMaterials` and the triangles in `cutBoxes` left out (but for what is
/// tagged `sceneryCut`, cut already), the old red and white kerbs (`Track_Kerbs_Visual`) hidden, the scan's
/// materials cleaned (scan-materials.ts: no metal but what is named so, rough enough, a see-through material
/// that is really opaque or cut out made so), and paint over the ground pulled towards the eye (the decal
/// nodes, a material's `depthOffset`), cut-outs told apart: leaves, fences and nets, others (leaf-shading.ts,
/// alpha-coverage.ts), and the road and what the ground is made of (asphalt-sheen.ts, surface-detail.ts,
/// ground-detail.ts). The rest of the web's rules are for later steps of milestone 7: the rough diffuse of
/// concrete, wetness, wires. Nodes are taken in the order Three.js takes
/// them, as a material's copy for paint keeps what it was then.
void prepareCircuitModel(Model& model, const TrackMesh& mesh);

} // namespace lcd
