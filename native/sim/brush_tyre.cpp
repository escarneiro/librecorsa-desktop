#include "sim/brush_tyre.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// How much of a loss of grip also brings the peak to a smaller slip
constexpr double kPeakSlipGripShare = 0.75;
constexpr double kLeastPeakSlip = 0.25;
/// Of 1 + slip ratio: a locked wheel's slip is large, not infinite
constexpr double kLeastRolling = 1e-3;
constexpr double kDecayScale = 0.6;
/// Past the peak every tyre loses at least this much grip per m/s
constexpr double kLeastSlidingLoss = 0.0025;

/// The share of the most force left when sliding, past the peak at 1
double slidingForce(const BrushTyre& tyre, double slip) {
    if (tyre.slidingDecay <= 0.0)
        return 1.0;
    const double over = slip - 1.0;
    return tyre.slidingLevel +
           (1.0 - tyre.slidingLevel) / (1.0 + kDecayScale * tyre.slidingDecay * over * over);
}

double combined(double x, double y, double exponent) {
    return exponent == 2.0 ? js::hypot(x, y)
                           : js::pow(js::pow(x, exponent) + js::pow(y, exponent), 1.0 / exponent);
}

double peakAlong(const BrushTyre& tyre, double peakSlip) {
    return js::max(0.02, peakSlip / js::max(0.1, tyre.stiffnessRatio));
}

} // namespace

BrushTyre makeBrushTyre(const TyreForceData& data, double peakSlip) {
    const double angle = js::atan(peakSlip);
    return {
        .peakSlip = peakSlip,
        .peakSlipPerLoad = js::tan((1.0 + data.peakSlipLoadGain) * angle) - peakSlip,
        .peakSlipLoad = data.peakSlipLoad.value_or(data.referenceLoad),
        .peakSlipPressureGain = data.peakSlipPressureGain,
        .stiffnessRatio = data.stiffnessRatio.value_or(peakSlip / js::max(1e-3, data.peakSlipRatio)),
        .combinedExponent = data.combinedExponent > 0.0 ? data.combinedExponent : 2.0,
        .fullness = data.fullness,
        .slidingLevel = data.slidingLevel,
        .slidingDecay = data.decays ? js::max(0.0, data.slidingDecay) : 0.0,
        .slidingSpeedLoss = data.slidingSpeedLoss,
        .relaxation = data.relaxationY,
    };
}

double brushPeakSlip(const BrushTyre& tyre, double load, double grip, double pressure) {
    const double loaded =
        tyre.peakSlip + ((load - tyre.peakSlipLoad) / tyre.peakSlipLoad) * tyre.peakSlipPerLoad;
    const double peak = (loaded * (1.0 + kPeakSlipGripShare * (grip - 1.0))) /
                        (1.0 + tyre.peakSlipPressureGain * (pressure - 1.0));
    return js::max(kLeastPeakSlip * tyre.peakSlip, peak);
}

BrushForces brushForces(const BrushTyre& tyre, double slipRatio, double sideSlip, double peakSlip) {
    // Slips against the speed of the tread, not of the road
    const double rolling = js::max(kLeastRolling, 1.0 + slipRatio);
    const double x = slipRatio / rolling;
    const double y = sideSlip / rolling;
    // And of each way's peak
    const double shareX = x / (peakSlip / tyre.stiffnessRatio);
    const double shareY = y / peakSlip;
    const double slip = combined(std::abs(shareX), std::abs(shareY), tyre.combinedExponent);
    if (slip < 1e-9)
        return {.x = 0.0, .y = 0.0, .slip = slip};

    const double size = combined(std::abs(x), std::abs(y), tyre.combinedExponent);
    const double slideX = x / size;
    const double slideY = y / size;
    if (slip <= 1.0) {
        // Part of the bristles stick, and push the way they are bent. The rest push the way they slide.
        const double free = 1.0 - slip;
        const double sticking = (1.0 + tyre.fullness) * 3.0 * slip * free * free;
        const double sliding = slip * slip * (3.0 - 2.0 * slip);
        return {.x = sticking * (shareX / slip) + sliding * slideX,
                .y = sticking * (shareY / slip) + sliding * slideY,
                .slip = slip};
    }
    const double force = slidingForce(tyre, slip);
    return {.x = force * slideX, .y = force * slideY, .slip = slip};
}

double brushStiffness(const BrushTyre& tyre, double peakSlip) {
    return (3.0 * (1.0 + tyre.fullness)) / peakSlip;
}

double brushRelaxation(const BrushTyre& tyre, double load, double slip) {
    const double atRest = 2.0 * tyre.relaxation * (1.0 + 0.3 * (load / 2000.0 - 1.0));
    const double sliding = js::min(1.0, js::max(0.0, slip));
    return js::max(0.25 * tyre.relaxation, atRest + (tyre.relaxation - atRest) * sliding);
}

double brushSpeedGrip(const BrushTyre& tyre, double slidingSpeed, double slip) {
    const double loss = tyre.slidingSpeedLoss * slidingSpeed;
    if (slip <= 1.0 || tyre.slidingSpeedLoss >= kLeastSlidingLoss)
        return 1.0 / (1.0 + loss);
    const double overPeak = slidingSpeed * (1.0 - 1.0 / slip);
    return 1.0 / (1.0 + loss + (kLeastSlidingLoss - tyre.slidingSpeedLoss) * overPeak);
}

double brushPeakBraking(const BrushTyre& tyre, double peakSlip) {
    const double along = peakAlong(tyre, peakSlip);
    return along / (1.0 + along);
}

double brushPeakDriving(const BrushTyre& tyre, double peakSlip) {
    const double along = peakAlong(tyre, peakSlip);
    return along / js::max(0.25, 1.0 - along);
}

} // namespace lcd
