#pragma once

#include "v4/slide.hpp"

#include <array>
#include <utility>

/// Physics V4's brush (upstream's `v4/brush_v4.rs`): three strips across the tread (inner, middle, outer),
/// each with its share of the load under a parabolic pressure along the patch. At theoretical slip σ the
/// adhesion zone shrinks with `θ = σ / tan α_peak`; a strip's force is `μ Fz_s (3θ − 3θ² + θ³)` while `θ < 1`
/// and `μ Fz_s` once the whole strip slides, its pneumatic trail falling from a/3 to 0 at `θ = 1`. Camber is
/// a slip of its own inside the slip vector; past the peak the rubber rubs by `Slide`'s law.
namespace lcd::v4 {

/// The compound's own curve, where the car has one (upstream's `BrushTyre`: only what the brush reads)
struct BrushCurve {
    /// Combined-slip exponent
    double exponent = 2.0;
    /// Extra fullness of the rising branch
    double fullness = 0.0;
    /// Grip lost per m/s of sliding speed
    double speedSensitivity = 0.0;
};

struct BrushParams {
    /// tan(lateral peak slip angle)
    double tanPeak = 0.0;
    /// Lateral over longitudinal peak slip
    double longStiffnessMult = 1.0;
    /// Patch half length (m)
    double halfLength = 0.0;
    /// Tread width (m)
    double width = 0.0;
    Slide slide;
    /// A strip's vertical rate (N/m)
    double stripRate = 0.0;
};

struct BrushInput {
    double fz = 0.0;
    double muX = 0.0;
    double muY = 0.0;
    /// Lagged slip ratio and tan(slip angle)
    double kappa = 0.0;
    double tanAlpha = 0.0;
    /// Camber's slip `k_γ sin γ` (+ for a lean to the left)
    double tanAlphaCamber = 0.0;
    /// −1 for a left wheel, +1 for a right one
    double inward = 0.0;
    /// Inner, middle, outer
    std::array<double, 3> shares{};
    std::array<double, 3> stripDz{};
    /// Sliding velocity (m/s)
    double vsx = 0.0;
    double vsy = 0.0;
    /// The wheel's surface speed (m/s; 0: locked)
    double surfaceMs = 0.0;
};

struct BrushOutput {
    double fx = 0.0;
    double fy = 0.0;
    double mzAlign = 0.0;
    double mxOverturn = 0.0;
    double pneumaticTrail = 0.0;
    double slidingFraction = 0.0;
    double slipNorm = 0.0;
    double slidingGrip = 0.0;
    double corneringStiffness = 0.0;
    double longStiffness = 0.0;
    std::array<double, 3> stripFz{};
    std::array<double, 3> stripFx{};
    std::array<double, 3> stripFy{};
    std::array<double, 3> stripPower{};
};

/// `x / √(x² + ε²)`
double smoothSign(double x, double eps);
/// `3θ − 3θ² + θ³`, 1 from θ = 1
double forceShare(double theta);
/// `(a/3)(1 − θ)³ / (1 − θ + θ²/3)`, 0 once sliding
double pneumaticTrail(double a, double theta);
/// The rack's trail: `(a/3) · ((1 − θ)² + θ · trail share)`
double rackPneumaticTrail(double a, double theta);
/// The rack's optional shoulder
double rackOutputTheta(double theta);
/// The strips' loads: their shares of `fz`, raised by the road standing higher under them, held above 2 % and
/// summing to `fz`
std::array<double, 3> stripLoads(double fz, const std::array<double, 3>& shares,
                                 const std::array<double, 3>& stripDz, double stripRate);
/// The lagged slips of a tyre rolling at walking pace, held to what its tread can store
std::pair<double, double> storedSlip(const BrushParams& p, double exponent, double kappa, double tanAlpha,
                                     double slideMs, double freeMs);
/// The slips held to 5 along their own direction
std::pair<double, double> holdSlips(double kappa, double tanAlpha);
/// The brush's forces at `in`, on the compound's own curve when given
void brush(const BrushParams& p, const BrushCurve* curve, const BrushInput& in, BrushOutput& out);

} // namespace lcd::v4
