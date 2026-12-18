#include "sim/tyre_load.hpp"

#include "core/jsmath.hpp"

#include <algorithm>

namespace lcd {

namespace {

constexpr double kCamberShift = 6.5;
constexpr double kLargestShift = 0.26;
/// Onto the outer strip, per sideways force over load
constexpr double kSideShift = 0.14;
/// Onto the middle strip, per metre of growth
constexpr double kGrowthCrown = 12.0;

constexpr double kLeastCarcassStiffness = 60'000.0;
/// Of the tyre's width: how far the carcass bends at most, and where the load is at most
constexpr double kLargestBend = 0.25;
constexpr double kLargestOffset = 0.45;
/// How far the load moves, of the width, per difference between the outer strips' shares
constexpr double kStripOffset = 0.06;

/// Friction goes with load to the power of this
constexpr double kLoadExponent = -0.085;

} // namespace

Strips stripLoads(const StripLoadInput& input) {
    const double fromCamber = std::clamp(input.camber * input.camberShift, -kLargestShift, kLargestShift);
    const double sideShift = kSideShift * js::min(1.0, js::max(0.0, input.camberShift) / kCamberShift);
    const double inwards = std::clamp(fromCamber - input.sideways * sideShift, -kLargestShift, kLargestShift);
    const double overPressure =
        input.bestPressure > 0.0 ? (input.pressure - input.bestPressure) / input.bestPressure : 0.0;
    const double crown = std::clamp(input.crown * overPressure + kGrowthCrown * input.growth, -0.2, 0.22);

    const double middle = std::clamp(1.0 / 3.0 + crown, 0.14, 0.62);
    const double inner = std::clamp((1.0 - middle) / 2.0 + inwards, 0.06, 0.8);
    const double outer = js::max(0.06, 1.0 - inner - middle);
    const double sum = inner + middle + outer;
    return {inner / sum, middle / sum, outer / sum};
}

double stripLoadGrip(const Strips& loads, const Strips& grips, double mean) {
    if (mean <= 0.0)
        return 1.0;
    const auto part = [&](std::size_t i) {
        return loads[i] * grips[i] * js::pow(3.0 * loads[i], kLoadExponent);
    };
    return (part(0) + part(1) + part(2)) / mean;
}

double tippingMoment(const TippingInput& input) {
    if (!(input.load > 0.0))
        return 0.0;
    // A stretched string's stiffness
    const double stiffness =
        !(input.corneringStiffness > 0.0) || !(input.relaxation > 1e-4)
            ? kLeastCarcassStiffness
            : js::max(kLeastCarcassStiffness, input.corneringStiffness / input.relaxation);
    const double largestBend = kLargestBend * input.width;
    const double bend = std::clamp(input.sideForce / stiffness, -largestBend, largestBend);
    const double uneven = input.inward * (input.strips[0] - input.strips[2]) * kStripOffset * input.width;
    const double largest = kLargestOffset * input.width;
    return input.load * std::clamp(bend + uneven, -largest, largest);
}

} // namespace lcd
