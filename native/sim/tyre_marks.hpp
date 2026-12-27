#pragma once

#include "sim/surface.hpp"

namespace lcd {

// What a sliding tyre leaves behind, from what its contact patch is doing (the web's sim/tyre-slide-fx.ts).
// It comes from the heat of the sliding: the load times how fast the tread slides over the road, once the
// patch slides as a whole, past the slip with the most grip.

struct TyreSlide {
    /// N
    double load = 0.0;
    /// 1 where the tyre gives the most force
    double slip = 0.0;
    /// Of the tread over the ground (m/s)
    double speed = 0.0;
    /// 0 rolling freely or driving, 1 standing still on a moving car
    double locked = 0.0;
};

/// @param tread how much faster than the road the tread goes, along the wheel (m/s)
/// @param road how fast the wheel's place goes over the road, the same way
double lockedShare(double tread, double road);

/// kW. A locked tyre's stays in one patch of its rubber, and counts for more.
double slideHeat(const TyreSlide& tyre);
/// How dark a mark it leaves on tarmac, 0 to 1
double markLevel(const TyreSlide& tyre);
/// How thickly it smokes on a dry road, 0 to 1. It leaves marks before it smokes.
double smokeLevel(const TyreSlide& tyre);

/// A tyre pressed on the ground with less than this has no hold on it, nor leaves anything (N)
inline constexpr double kLeastMarkLoad = 300.0;

/// What a wheel is on, as far as it matters to what it leaves there or throws up
enum class Under { Nothing, Road, Kerb, Paved, Grass, Gravel };
/// @param load of the wheel (N)
Under underWheel(Surface surface, double load);

} // namespace lcd
