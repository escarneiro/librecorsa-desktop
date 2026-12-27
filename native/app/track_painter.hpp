#pragma once

#include "content/track_scenery.hpp"
#include "render/road_surface.hpp"
#include "sim/track.hpp"

namespace lcd {

/// Paints the surfaces of a circuit without a model, as the web version does on its canvases. Needs the
/// QGuiApplication, for its fonts.
TrackPictures paintTrackPictures();

/// The rubber along the racing line and where water gathers, seen from above (the web's createRacingLineMask)
/// @param side of the picture, in pixels
RubberLine paintRubberLine(const Track& track, int side = 2048);

} // namespace lcd
