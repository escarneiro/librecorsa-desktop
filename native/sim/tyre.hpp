#pragma once

#include "core/curve.hpp"
#include "sim/brush_tyre.hpp"
#include "sim/tyre_data.hpp"

#include <array>
#include <optional>

namespace lcd {

/// An axle's tyres, made ready for use: what doesn't change as the car drives. Loads are in N.
class Tyre {
public:
    /// `size` is the tread's width times its radius, against the front tyre's
    explicit Tyre(TyreData data, double size = 1.0);

    TyreData data;
    double size = 1.0;

    /// Temperature (°C) against grip, pressure (psi) against spring rate (N/m)
    Curve grip;
    Curve springRate;
    /// Degrees of camber against grip, kilometres slid against grip, and load against friction
    std::optional<Curve> camberGrip;
    std::optional<Curve> wearGrip;
    std::optional<Curve> frictionY;
    std::optional<Curve> frictionX;

    /// Missing for a Magic Formula tyre
    std::optional<BrushTyre> brush;
    /// The tangent of the slip angle of the most force at the reference load, and that force
    double peakSlip = 0.0;
    double peakForce = 0.0;
    /// Slip ratios of the most force, without their signs
    double peakBraking = 0.0;
    double peakDriving = 0.0;
    /// The Magic Formula's: sin(c atan(b slip))
    double magicB = 0.0;
    double magicC = 0.0;
    /// The sideways push of a leaning tyre grows no more from this camber (rad)
    double largestCamber = 0.0;

    /// Temperatures between which the grip is at its best
    std::array<double, 2> peakTemperatures{};
    /// Temperatures of the bulk below which a Magic Formula tyre grains, up to which it heals, and from which
    /// it blisters
    double grainsBelow = 0.0;
    double healsTo = 0.0;
    double blistersAbove = 0.0;
    double overheating = 0.0;

    /// Kilometres slid, 0 without a curve; and the wear at which the grip falls away
    double wornOutAt = 0.0;
    double wearCliff = 0.0;

    /// What the data may leave out
    double bulkCapacity = 0.0;
    double surfaceToBulk = 0.0;
    double bulkToCarcass = 0.0;

    /// The most friction at a load, before heat, pressure, wear and water
    double frictionSideways(double load) const;
    double frictionAlong(double load) const;
    /// Cornering stiffness over that at the reference load
    double stiffness(double load) const;
    /// For a Magic Formula tyre, `peakSlip` at another load
    double peakSlipAt(double load) const;

    /// The Magic Formula: share of the most force at a slip, 1 at the peak
    double magicForce(double slip) const;
    struct Forces {
        double x = 0.0;
        double y = 0.0;
        /// The slips with their effect on each other
        double slipX = 0.0;
        double slipY = 0.0;
    };
    /// Shares of the most force each way, for slips that are 1 at their peaks
    Forces magicForces(double slipX, double slipY) const;

    /// Times the grip and the spring rate
    double pressureGrip(double pressure) const;
    double warmStiffness(double carcassTemperature) const;
};

/// Of the radius, from spinning (m)
double beltGrowth(double spin);

/// What the tyre is set to at `TyrePressureData::coldTemperature` when the player doesn't choose (psi)
double usualColdPressure(const TyreData& data);
/// Whether it's kept in blankets before a race, and how warm (°C)
bool usesBlankets(const TyrePressureData& data);
double blanketTemperature(const TyreData& data);

} // namespace lcd
