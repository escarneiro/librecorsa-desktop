#pragma once

#include "core/curve.hpp"
#include "sim/ground.hpp"

#include <span>

/// Worn, dirty and flat-spotted treads. Wear goes from 0, new, to 1, and dirt from 0 to 1.
namespace lcd {

/// The grip left, for tyres whose data has no curve for it
double wornGrip(double wear);

/// The wear from which the grip falls away. `curve` is `TyreWearData::curve`, or null for `wornGrip`'s.
double wearCliff(const CurvePoints* curve);

/// The dirt after `step` seconds at `speed` (m/s): loose ground dirties the tread, road cleans it. `marbles`
/// is how much loose rubber lies there, from 0 to 1.
double treadDirt(double dirt, Surface surface, double speed, double step, double marbles);

/// Below this a flat spot changes nothing
inline constexpr double kLeastFlatSpot = 0.005;
/// The share of `flatSpotShake` that the steering gets, next to what the changing radius does by itself
inline constexpr double kFlatSpotShakeShare = 0.45;

/// A tyre worn flat somewhere round its tread. `wear` has the same share of the way round for each number.
struct FlatSpot {
    /// From 0 to 1
    double severity = 0.0;
    std::span<const float> wear;
    /// The wheel's angle, and its change
    double rotation = 0.0;
    double spin = 0.0;
};

/// The radius missing where the tyre stands now, and its change
struct RadiusLoss {
    /// m
    double size = 0.0;
    /// m/s
    double rate = 0.0;
};
RadiusLoss radiusLoss(const FlatSpot& spot, double radius, double patchHalfLength);

/// Shakes the steering once a turn, most when the flat spot meets the road (Nm)
double flatSpotShake(const FlatSpot& spot, double load);

} // namespace lcd
