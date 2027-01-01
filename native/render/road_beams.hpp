#pragma once

#include "content/headlamps.hpp"
#include "core/vector3.hpp"

#include <cstddef>
#include <span>
#include <vector>

/// The other cars' headlamps on the circuit (the web's `opponent-beams.ts`): one beam for both of a car's, of
/// the cars nearest to the camera. They light the circuit alone, not the cars, and make no highlights.

namespace lcd {

inline constexpr std::size_t kMostOthersBeams = 8;

/// The nearest of them, the nearest first
/// @param most how many are drawn; more than kMostOthersBeams are never
std::vector<RoadBeam> nearestBeams(std::span<const RoadBeam> beams, const Vector3& eye, std::size_t most);

} // namespace lcd
