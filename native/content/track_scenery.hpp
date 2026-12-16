#pragma once

#include "content/model.hpp"
#include "sim/track.hpp"

namespace lcd {

/// What is painted on a circuit without a model of its own. Textures run from the picture's top left.
struct TrackPictures {
    /// Across the road, and along 30 m of it
    Image road;
    /// The run-off on the left, its outer edge first, and then the one on the right; along 36 m
    Image runoff;
    Image grass;
    /// The boards along the barriers, for 28 m
    Image boards;
};

/// The scenery the web version gives a circuit without a model, made from its data alone: road, start line,
/// kerbs, run-off, barriers with boards, three bridges, and grass all around (`scene-builder.ts`). In the
/// circuit's own coordinates.
Model makeTrackScenery(const Track& track, TrackPictures pictures);

} // namespace lcd
