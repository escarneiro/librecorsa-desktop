#pragma once

#include "content/model.hpp"
#include "sim/sight_lines.hpp"

#include <vector>

namespace lcd {

/// What of a circuit's model stands between its cameras and its road: all that is drawn, but what is all but
/// clear and what drifts high over it (the web's `sightLineOccluders`, camera-rig.ts)
std::vector<SightTriangle> sightBlockers(const Model& circuit);

} // namespace lcd
