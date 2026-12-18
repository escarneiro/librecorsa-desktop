#pragma once

#include "content/track_scenery.hpp"

namespace lcd {

/// Paints the surfaces of a circuit without a model, as the web version does on its canvases. Needs the
/// QGuiApplication, for its fonts.
TrackPictures paintTrackPictures();

} // namespace lcd
