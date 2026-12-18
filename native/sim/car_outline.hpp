#pragma once

#include "sim/car_data.hpp"
#include "sim/ground.hpp"

#include <vector>

namespace lcd {

/// The corners of a car seen from above, where barriers touch it, from its centre of mass: x to its left, z
/// forward (the web's `body-outline.ts`). They go round its body's plan and its wheels. Without a plan, as on
/// a car with open wheels, they are its nose, wheels, sides and tail, and not in order around it.
/// @param tyres those it is built on
std::vector<GroundPoint> carOutline(const CarData& car, const Compound& tyres);

} // namespace lcd
