#pragma once

#include <array>
#include <optional>

/// Physics V4's aquaplaning, strip by strip (upstream's `v4/wet_v4.rs`): each of the brush's strips presses
/// on the water with its own load over its own area, and lifts once the road speed passes its critical speed
/// (which grows with the square root of that pressure, with what the grooves clear and as the film thins). A
/// slick's strips plane at NASA's measured speed for its inflation, and lift by `(v / v_crit)²`. Before any
/// strip lets go, the water's wedge shortens the patch. Over 0.6 mm the tyre ploughs.
namespace lcd::v4 {

/// What the water code reads of a compound's wet traits
struct WetTraits {
    double wetGrip = 0.0;
    double clearMm = 0.0;
    std::optional<double> treadDepthMm;
};

struct WaterInput {
    double fz = 0.0;
    std::array<double, 3> shares{};
    double halfLength = 0.0;
    double width = 0.0;
    double pressurePsi = 0.0;
    double waterMm = 0.0;
    double speed = 0.0;
    double wear = 0.0;
    double severity = 1.0;
};

struct WaterOutput {
    std::array<double, 3> stripKpa{};
    std::array<double, 3> criticalSpeed{};
    std::array<double, 3> lift{};
    double hydroplaneRatio = 0.0;
    double gripLoadShare = 1.0;
    std::array<double, 3> gripShares{};
    double halfLengthScale = 1.0;
    double filmGrip = 1.0;
    double clearMm = 0.0;
    double drag = 0.0;
    double waterFlux = 0.0;
};

/// `1 − e^(−mm/0.4)` (exact `exp`)
double wetnessOfFilm(double waterMm);
double clearingMm(const WetTraits& traits, double wear);
double criticalSpeed(double kpa, double waterMm, double clearMm);
double planingSpeed(double kpa, double waterMm, double clearMm);
double filmGrip(const WetTraits& traits, double waterMm, double severity);
WaterOutput tyreWater(const WetTraits& traits, const WaterInput& in);

} // namespace lcd::v4
