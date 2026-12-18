#pragma once

#include "content/model.hpp"
#include "sim/car_data.hpp"

#include <optional>

namespace lcd {

/// How far the underside of a car's model is above the floor that its physics drive on, at rest (the web's
/// `body-floor.ts`). Lowering the body by it, on its wheels, makes what is seen scrape when the physics do.
/// Nothing for a model without `BODY` or wheels, or with too little level underside to tell.
std::optional<double> floorGap(const Model& model, const CarData& car);

} // namespace lcd
