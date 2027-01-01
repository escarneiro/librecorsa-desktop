#pragma once

#include "sim/ground.hpp"

#include <array>

/// Physics V4's contact patch (upstream's `lc-track/src/enveloping.rs`): the ground under a tyre sampled at 3
/// × 5 places, three strips across the tread and five stations along the patch, and folded into one plane.
/// Each station weighs as the patch's pressure does there, each strip a third, over the places that found
/// ground:
/// - the height is the weighted mean, so a step rises under the patch over its whole length, as a tread wraps
/// a kerb;
/// - the plane is the weighted least-squares one through the places: its normal, its slope along and its roll
/// across;
/// - each strip's height off that plane (0 on any plane) loads its third of the tread more or less;
/// - the surface is the one that carries the most weight, and the kerb's share that of the places on one.
/// A smooth ground is asked at the middle alone.

namespace lcd::v4 {

/// Of the patch's pressure at its five stations, from its back to its front: they add up to 1
inline constexpr std::array<double, 5> kStationWeights{0.10, 0.25, 0.30, 0.25, 0.10};
/// The stations' places along it, in half lengths
inline constexpr std::array<double, 5> kStations{-1.0, -0.5, 0.0, 0.5, 1.0};
inline constexpr std::size_t kStrips = 3;
inline constexpr std::size_t kPlaces = kStrips * kStations.size();
/// The least and most half length (m)
inline constexpr double kShortestHalf = 0.06;
inline constexpr double kLongestHalf = 0.18;
/// Rise over run the plane may have, either way
inline constexpr double kSteepestPlane = 0.6;

/// Half the patch's length (m) of a tyre of radius `radius` pressed in by `deflection`: the chord, held
/// between `kShortestHalf` and `kLongestHalf`
double patchHalfLength(double radius, double deflection);

/// What the patch found
struct PatchGround {
    /// The plane under the tyre: its height under the middle, its normal, the surface with the most weight
    /// (with its traits and layer), and the weighted mean grip
    GroundHit hit;
    /// rad, + rising ahead
    double slope = 0.0;
    /// rad, + rising to the left
    double roll = 0.0;
    /// Each strip's mean height off the plane (m): right, middle, left
    std::array<double, 3> strips{};
    /// Share of the fifteen places on a kerb or sausage
    double kerb = 0.0;
    /// Places that found ground
    unsigned places = 0;
};

struct TreadPatch {
    double halfLength = 0.0;
    /// The outer strips lie a third of it either side of the middle
    double treadWidth = 0.0;

    static TreadPatch forTyre(double radius, double deflection, double treadWidth);

    /// The places, strip by strip (`strip * 5 + station`), for a patch at `x`, `z` heading along the level
    /// unit vector `ahead`
    std::array<GroundPoint, kPlaces> places(double x, double z, GroundPoint ahead) const;

    /// The ground under the patch, none above `from`. False, and `out` as it was, when no place has any.
    bool under(Ground& ground, double x, double z, double from, GroundPoint ahead, PatchGround& out) const;
};

} // namespace lcd::v4
