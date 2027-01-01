#pragma once

#include "v4/car_config.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

/// lc-sim's brake hydraulics, ABS and TC laws (`brake_hydraulics.rs`) and its discs' heat, wear and pads
/// (`brake_physics.rs`), upstream revision 10
namespace lcd::v4 {

// brake_hydraulics.rs
enum class AbsValvePhase : std::uint8_t { Build = 0, Hold = 1, Dump = 2 };
struct BrakeHydraulicParams {
    double buildLagS = 0.0;
    double releaseLagS = 0.0;
    double absDumpLagS = 0.0;
    double absBuildLagS = 0.0;
};
constexpr BrakeHydraulicParams kBbwHydraulicParams{0.012, 0.012, 0.006, 0.01};
constexpr BrakeHydraulicParams kRaceHydraulicParams{0.015, 0.014, 0.007, 0.012};
constexpr BrakeHydraulicParams kRoadHydraulicParams{0.018, 0.016, 0.008, 0.014};
BrakeHydraulicParams resolveBrakeHydraulicParams(const BrakesData& brakes);
double stepWheelHydraulicPressure(double currentP, double targetP, bool absModulating,
                                  const BrakeHydraulicParams& params, double h);
double brushPeakBrakeSlipRatio(double tanPeak, double longStiffnessMult);
double brushPeakDriveSlipRatio(double tanPeak, double longStiffnessMult);
/// The braking slip an ABS reads on a wheel (the Rust's `abs_wheel_slip` of its `WheelState`)
double absWheelSlip(double slipRatio, double fz, double vx, double omega, double rollingRadius);
double lowGripSlipScale(double gripState);
struct AbsTargetInput {
    double peakBrakeSlip = 0.0;
    double nominalPeakBrakeSlip = 0.0;
    double gripState = 0.0;
    double rearLatGuard = 0.0;
    std::optional<double> mapShare;
    double tableTarget = 0.0;
};
double computeAbsWheelTarget(const AbsTargetInput& in);
struct AbsChannelStepInput {
    double currentCut = 0.0;
    double slipLock = 0.0;
    double wheelAccelRadS2 = 0.0;
    double carDecelRadS2 = 0.0;
    double rollingRadiusM = 0.0;
    double speedMs = 0.0;
    double effTarget = 0.0;
    double gripState = 0.0;
    double absRateHz = 0.0;
    double absApplyShare = 0.0;
    double absReleaseShare = 0.0;
    double reapplyScale = 0.0;
    double absGain = 0.0;
    double absFloor = 0.0;
    double absAnticipationS = 0.0;
    double h = 0.0;
    std::optional<double> holdBandShare;
    std::optional<double> decelGateShare;
};
struct AbsChannelStepOut {
    double cut = 0.0;
    AbsValvePhase phase = AbsValvePhase::Build;
};
void stepAbsChannelValve(const AbsChannelStepInput& in, AbsChannelStepOut& out);
double absSolenoidPulseFactor(double phase01, double duty, double depth);
struct TcDynamicPeakOut {
    double targetScale = 0.0;
    double peakDriveSlip = 0.0;
    double peakSlipAngleRad = 0.0;
};
void computeTcDynamicPeak(double tcBaseTarget, double liveDriveL, double liveDriveR, double nomDriveL,
                          double nomDriveR, double gripL, double gripR, double peakSaL, double peakSaR,
                          double fallbackSaRad, TcDynamicPeakOut& out);

// brake_physics.rs
using BrakeCompoundKind = DiscMaterial;
using BrakePadMuCurve = std::span<const std::array<double, 2>>;
bool isCarbonBrake(BrakeCompoundKind compound);
double defaultDiscThicknessMm(BrakeCompoundKind compound, bool front);
struct BrakeDiscState {
    double surfaceTempC = 0.0;
    double coreTempC = 0.0;
    double padGlazingFactor = 0.0;
    double muFactor = 0.0;
    double discThicknessMm = 0.0;
    double initialThicknessMm = 0.0;
};
BrakeDiscState createBrakeDiscState(double initialTempC, BrakeCompoundKind compound,
                                    std::optional<BrakePadMuCurve> padCurve, double thicknessMm);
void resetBrakeDiscState(BrakeDiscState& state, double tempC, BrakeCompoundKind compound,
                         std::optional<BrakePadMuCurve> padCurve, double thicknessMm);
double evaluateBrakePadMuFactor(double surfaceTempC, BrakeCompoundKind compound, double padGlazingFactor,
                                std::optional<BrakePadMuCurve> padCurve);
void stepBrakeDiscThermal(BrakeDiscState& state, double frictionTorqueNm, double wheelOmegaRadS,
                          double carSpeedMs, double ambientC, double dt, BrakeCompoundKind compound,
                          double coolingScale, double wetness, std::optional<BrakePadMuCurve> padCurve);
void discWearAndGlaze(BrakeDiscState& state, BrakeCompoundKind compound, double brakePowerW, double dt);
double computeDynamicBrakeMigration(double baseFrontBias, double brakePedal, double migrationRange,
                                    double rampStart, double exponent);

} // namespace lcd::v4
