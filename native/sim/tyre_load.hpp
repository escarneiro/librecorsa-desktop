#pragma once

#include <array>

namespace lcd {

/// Something for each strip of a tread: the inner one, towards the car's middle, then the middle and the
/// outer
using Strips = std::array<double, 3>;

/// What moves a tyre's load across its tread
struct StripLoadInput {
    /// rad, + with the top towards the car
    double camber = 0.0;
    double pressure = 0.0;
    double bestPressure = 0.0;
    /// `TyreHeatData::pressureCrown`
    double crown = 0.0;
    /// Of the radius, from spinning (m)
    double growth = 0.0;
    /// `TyreHeatData::camberShift`
    double camberShift = 6.5;
    /// Sideways force over load, + towards the car
    double sideways = 0.0;
};

/// The share of the load on each strip. They add up to 1.
Strips stripLoads(const StripLoadInput& input);

/// Times the grip of the same tyre evenly loaded: a strip with more load grips less for each newton. `grips`
/// are the strips', from their temperature, and `mean` is their mean weighted by load.
double stripLoadGrip(const Strips& loads, const Strips& grips, double mean);

struct TippingInput {
    double load = 0.0;
    /// N, + to the left
    double sideForce = 0.0;
    double width = 0.0;
    /// 1 for a wheel on the right of the car, -1 on the left
    double inward = 1.0;
    Strips strips{};
    /// N per rad of slip
    double corneringStiffness = 0.0;
    /// Without slip (m)
    double relaxation = 0.0;
};

/// The moment about where the wheel points (Nm): the load is to one side of the wheel, as the carcass bends
/// sideways and the strips carry different loads
double tippingMoment(const TippingInput& input);

} // namespace lcd
