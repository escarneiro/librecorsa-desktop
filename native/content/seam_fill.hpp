#pragma once

#include "content/model.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// A point of the lap, and how far from it the road's edges are filled (m)
struct LapReach {
    double x = 0.0;
    double z = 0.0;
    double reach = 0.0;
};

/// The web's `fillRoadSeams` (seam-fill.ts): fills the open seams along a converted circuit's road edges. A mod's
/// asphalt and the terrain beside it often don't meet, and through the slit the eye sees the sky's ground below the
/// horizon. Under each outer edge of the asphalt (the meshes in the road materials that lie flat) this lays a strip
/// 0.3 m wide, drawn as the surface beside it (its material, and its normals and picture places carried on from that
/// surface's own triangle), starting just under the asphalt's edge and staying under whatever surface is there. Each
/// surface's strips are a mesh of their own (`<surface>_seam_fill`, tagged `seamFill` and `onGround`) under the
/// `Track_Model` that surface is in.
///
/// After `fitVisualRoad`, on the fitted heights, and before the model is made ready for drawing
/// (`prepareCircuitModel`), as the web does.
/// @param lap the lap's points (the web's: every sample, reaching half its width and 15 m more); without them every
///   edge is filled
/// @return how many pieces of edge it filled
int fillRoadSeams(Model& model, const std::vector<std::string>& roadMaterials,
                  const std::optional<std::vector<LapReach>>& lap = std::nullopt);

} // namespace lcd
