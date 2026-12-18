#pragma once

#include "sim/tyre_data.hpp"

/// A tyre as bristles that bend, then slide (the web's `brush-tyre.ts`; Pacejka, Tire and Vehicle Dynamics,
/// chapter 3). Sideways slips are tangents of the slip angle.
namespace lcd {

struct BrushTyre {
    /// The slip of the most force, at the reference load, and its change over one more such load
    double peakSlip = 0.0;
    double peakSlipPerLoad = 0.0;
    double peakSlipLoad = 0.0;
    double peakSlipPressureGain = 0.0;
    double stiffnessRatio = 1.0;
    double combinedExponent = 2.0;
    double fullness = 0.0;
    double slidingLevel = 1.0;
    /// 0 when the force stays at its peak
    double slidingDecay = 0.0;
    double slidingSpeedLoss = 0.0;
    double relaxation = 0.0;
};

/// `peakSlip` is the tangent of the data's angle
BrushTyre makeBrushTyre(const TyreForceData& data, double peakSlip);

/// The sideways slip of the most force. `grip` is 1 for a tyre at its best, and `pressure` is relative to the
/// best one.
double brushPeakSlip(const BrushTyre& tyre, double load, double grip, double pressure);

/// Shares of the most force each way: x along the wheel, y with the slip
struct BrushForces {
    double x = 0.0;
    double y = 0.0;
    /// Both slips together, 1 at the peak
    double slip = 0.0;
};
BrushForces brushForces(const BrushTyre& tyre, double slipRatio, double sideSlip, double peakSlip);

/// Share of the most force per unit of slip, without slip
double brushStiffness(const BrushTyre& tyre, double peakSlip);
/// How far the tyre rolls before its force follows the slip (m)
double brushRelaxation(const BrushTyre& tyre, double load, double slip);
/// Times the grip, at a sliding speed in m/s
double brushSpeedGrip(const BrushTyre& tyre, double slidingSpeed, double slip = 1.0);

/// Slip ratios of the most force along the wheel, without their signs
double brushPeakBraking(const BrushTyre& tyre, double peakSlip);
double brushPeakDriving(const BrushTyre& tyre, double peakSlip);

} // namespace lcd
