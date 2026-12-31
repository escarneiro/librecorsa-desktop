#pragma once

#include "content/model.hpp"
#include "sim/track_data.hpp"

#include <span>

namespace lcd {

/// Lays the pictures of a city's asphalt and road markings flat on the ground, one to a metre, east and south
/// (`layRoadTextures`): the model's own places for them were counted from the map's far corner, and packing it rounded
/// them off to whole pictures
void layCityRoad(Model& model);

/// Puts rows of red and white barriers where the map ends across its streets, on its invisible edge
/// (`buildRoadClosures`)
void closeStreets(Model& model, std::span<const ClosedStreet> streets);

} // namespace lcd
