#pragma once

#include "v4/brakes.hpp"
#include "v4/car_config.hpp"
#include "v4/lut.hpp"
#include "v4/slide.hpp"
#include "v4/tyre_heat.hpp"
#include "v4/tyre_laws.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>

/// The V4 car's pure helpers and constants (lc-sim's `vehicle/helpers.rs` and `vehicle/config_ext.rs`,
/// upstream revision 10): spring, damper and bump-rubber laws, the tyre's runtime tables and its peak and
/// slip laws, wear cliffs, the ride-height aero map, the blankets and the turbo's boost
namespace lcd::v4 {

constexpr double kG = 9.81;
constexpr double kDeg2Rad = std::numbers::pi / 180.0;
constexpr double kRad2Deg = 180.0 / std::numbers::pi;
constexpr double kMinRollingRadiusM = 0.1;
constexpr double kRpm2Rads = std::numbers::pi / 30.0;
constexpr double kRads2Rpm = 30.0 / std::numbers::pi;
constexpr std::size_t kSolverIterations = 8;
constexpr double kAutoDownshiftHoldS = 1.0;
constexpr double kAutoLugShare = 0.65;
constexpr double kAutoBrakeDownshiftPedal = 0.3;
constexpr double kAutoBrakeDownshiftGapS = 0.25;
constexpr double kV4AutoDownshiftLand = 0.80;
constexpr double kV4AutoFirstGearBelow = 0.50;
constexpr double kAiKickdownThrottle = 0.6;
constexpr double kAiKickdownPowerGain = 1.2;
constexpr double kAiKickdownRpmShare = 0.8;
constexpr double kAiKickdownAfterUpshiftS = 1.5;
constexpr double kAiKickdownAfterDownshiftS = 0.5;
constexpr double kStandstillMs = 2.0;
constexpr double kMotoWalkingMs = 5.0 / 3.6;
constexpr double kMotoReverseBrake = 0.1;
constexpr double kMotoClutchPulled = 0.5;
constexpr double kMotoLockoutS = 0.25;
constexpr double kGroundProbeUpM = 0.6;
constexpr double kContactPatchMinHalfLengthM = 0.075;
constexpr double kTreadHalfWidthShare = 0.42;
constexpr double kRoadAttitudeProbeUpM = 1.5;
constexpr double kRoadAttitudeMaxRad = 0.6;
constexpr double kRailScrubShare = 0.06;
constexpr double kRailLimiterShare = 0.97;
/// `Math.tan(ROAD_ATTITUDE_MAX_RAD)` as V8 rounds it
inline constexpr double kContactMaxSlope = std::bit_cast<double>(std::uint64_t{0x3fe5'e472'e03a'280c});
constexpr double kBlownUpSpeedMs = 200.0;
constexpr double kBlownUpSpinRads = 40.0;
constexpr double kStepClimbMinM = 0.0005;
constexpr double kDroopStopRate = 1'000'000.0;
constexpr double kDroopStopDamp = 3000.0;
constexpr double kLowSpeedDamping = 0.3;
constexpr double kLowSpeedFadeMs = 4.0;
constexpr double kRollLossFallK = 70.0;
constexpr double kRollLossMin = 0.4;
/// `Math.log(1.02)` as V8 rounds it
inline constexpr double kWearPerCLn = std::bit_cast<double>(std::uint64_t{0x3f94'4723'd272'a7f6});
constexpr double kWearTempFactorMin = 0.5;
constexpr double kWearTempFactorMax = 3.0;
constexpr double kHeatHistoryLossPerSqrtKks = 0.0025;
constexpr double kHeatHistoryMaxLoss = 0.08;
constexpr double kTreadConditionRate = 1e-6;
constexpr double kGrainWearOffRate = 5e-7;
constexpr double kCamberThrustFullMs = 3.0;
constexpr double kMaxEffSlipAngleRad = 1.5;
constexpr double kFfbReferenceNm = 600.0;
constexpr double kKerbStrikeFxPerN = 0.35;
constexpr std::array<double, 2> kDiffBrakePhase{0.02, 0.2};
constexpr std::array<double, 2> kDiffPowerPhase{0.1, 0.4};
constexpr std::array<double, 2> kDiffTurnedInDeg{1.0, 6.0};
constexpr double kDiffHispdBlendKmh = 20.0;
constexpr double kRevLimiterBand = 0.003;
constexpr double kAwdThrottleEngage = 0.05;
constexpr double kAwdBrakeRelease = 0.1;
constexpr double kEAxleFadeCharge = 0.02;
constexpr double kEdHoldCharge = 0.8;
constexpr double kEdHoldBand = 0.5;
constexpr double kEAxleChargeEfficiency = 0.9;
constexpr double kEAxleRegenMaxG = 0.5;
constexpr double kEAxleEngineChargeBrake = 0.05;
constexpr double kAcRecovery = 0.5;
constexpr double kDeliveryFilterSnap = 0.001;
constexpr std::size_t kFfbSubframeMax = 8;
constexpr double kDefaultFfbMechanicalTrailM = 0.012;
constexpr double kSteerComplianceTauS = 0.015;
constexpr double kAirSlipDecayTauS = 0.019;
constexpr double kPlankRate = 2'000'000.0;
constexpr double kPlankDamp = 20'000.0;
constexpr double kPlankFriction = 0.35;
constexpr double kPlankProbeUpM = 0.05;
constexpr double kPlankOutlineTextureHalfLengthM = 0.05;
constexpr double kSparkFirstMaxMotorShare = 0.25;
constexpr double kCoolantHeatShare = 0.6;
constexpr double kCoolantRadiatorStep = 0.12;
constexpr double kCoolantCapacityS = 85.0;
constexpr double kCoolantDerateFromC = 112.0;
constexpr double kCoolantV4DesignRiseK = 50.0;
constexpr double kPlankHalfWidthM = 0.15;
constexpr double kPlankExpCapM = 0.025;
constexpr double kWallRestitution = 0.2;
constexpr double kWallMaxReboundMs = 5.0;
constexpr double kWallFriction = 0.5;
constexpr std::size_t kWallEndPasses = 2;
constexpr double kWallSkinM = 0.001;
constexpr double kWallMaxPushMs = 100.0;
constexpr double kWallYSlackM = 0.3;
constexpr double kWallImpactEventMs = 2.0;
constexpr double kWallImpactHarderMs = 4.0;
constexpr double kStripLoadSensitivity = -0.085;
constexpr std::array<double, 5> kEngineMapTorqueScale{1.0, 0.985, 0.96, 0.925, 0.87};
constexpr double kWearCliffRateRatio = 3.0;
constexpr double kWearCliffMinLoss = 0.03;
constexpr double kWearNoCliffShare = 0.7;
constexpr double kWearStopMaxLoss = 0.2;
constexpr double kMinLoadRatio = 0.05;
constexpr double kGripTempSurfaceShare = 0.3;
constexpr double kMaxGrowthSpinRads = 350.0;
constexpr double kScrubMaxSlip = 3.0;
constexpr double kScrubFullSpinRads = 20.0;
constexpr double kStefanBoltzmann = 5.670374419e-8;
constexpr double kRimWetSprayScale = 10.0;
constexpr std::size_t kErsLapBins = 64;
constexpr double kRearKinCacheM = 0.0005;
/// lc-track's `patch_load.rs`: the shift of contact pressure onto the inner strip per radian of camber
constexpr double kStripCamberShift = 6.5;

// config_ext.rs
constexpr double kDefaultFrictionLimitAngleDeg = 7.5;
constexpr double kTyreBlanketMaxC = 80.0;

struct BumpRubberDefaults {
    double damper = 0.0;
    double risingDamper = 0.0;
    double reboundElasticShare = 0.0;
    double reboundDamperShare = 0.0;
};
constexpr BumpRubberDefaults kBumpRubberDefaults{2400.0, 60'000.0, 0.55, 0.15};

/// A wheel's rim and tyre cavity heat data, all of it
struct RimGas {
    double rimHeatCapacityJK = 4600.0;
    double rimBrakeOverlapAreaM2 = 0.07;
    double discToRimEmissivity = 0.58;
    std::array<double, 2> discToRimConvectionWK{2.8, 0.08};
    std::array<double, 2> rimToAmbientConvectionWK{6.5, 0.52};
    double rimToGasConductanceWK = 16.5;
    double carcassToGasConductanceWK = 22.0;
    double gasHeatCapacityJK = 52.0;
    double carcassVolumeStretchPerPsi = 0.0018;

    RimGas merged(const std::optional<RimGasCavityThermalDataPartial>& p) const;
};

struct AiLiteLevers {
    bool kinematicsOncePerStep = false;
    bool rearKinematicsCache = true;
    bool skipRoadTexture = false;
    bool plankProbeOncePerStep = true;
    unsigned farSubsteps = 1;
    double farDistanceM = 300.0;
    double railDistanceM = 600.0;
    double railExitDistanceM = 500.0;
    double railDwellS = 1.5;
    double battlePromoteM = 60.0;
    unsigned tier2AutopilotDiv = 2;
    bool tier3Kinematic = true;
    double railPaceFactor = 0.992;
};
constexpr AiLiteLevers kAiLiteLevers{};

/// The TS's comparison form (`x < lo ? lo : x > hi ? hi : x`): a NaN passes through
inline double clampTs(double x, double lo, double hi) {
    return x < lo ? lo : x > hi ? hi : x;
}
inline double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}
double smoothstepAt(double x, double min, double max);
std::pair<double, double> underShaftLimit(double ice, double motor, double capNm, bool motorGivesWay);
double rollingHeatLossAt(double tempC, double refC);
double wearTemperatureFactor(double tStarC, double refC);
double heatHistoryGrip(double hKs, double lossPerSqrtKks);
double flatSpotThumpNm(double severity, double rotationRad, double omega, double fz,
                       std::span<const double> sectorWear);

struct TyreLayers {
    double cSurf = 0.0;
    double cSub = 0.0;
    double cCore = 0.0;
    double g12 = 0.0;
    double g23 = 0.0;
    double fricToSub = 0.0;
    double rollToSub = 0.0;
};
TyreLayers tyreLayers(const TyresThermalPatchData& th);

double springForce(double deflection, const SuspensionSettingUnits& s);
double springDeflectionFor(double force, const SuspensionSettingUnits& s);
double damperForce(const DamperSettingsUnits& d, double v, double knee, double reboundKnee);
double stripLoadGrip(const std::array<double, 3>& sh, double g0, double g1, double g2, double thermalRaw);
/// lc-track's `compute_contact_band_load_shares`: the inner, middle and outer strips' shares of a patch's
/// load
void computeBandLoadShares(std::array<double, 3>& out, double camberInRad, double pressurePsi,
                           double optimalPsi, double crownGain, double growthM, double camberShift,
                           double fyInOverFz);
double cot(double deg);
double diffDialLevel(double dial);
double rampDiffDial(double level);
double aeroLag(double h, double tau);
double bumpRubberForce(const BumpStopSettingsUnits& bs, double into, double v, double dampMax);
/// (B, C)
std::pair<double, double> fitMagicFormula(double falloff);

struct RhOut {
    double cl = 0.0;
    double cd = 0.0;
    double balance = 0.0;
};
RhOut evalRhMap(const AeroRideHeightMap& map, double front, double rear);
bool inLapWindow(double p, double start, double end);

struct GrainThresholds {
    double grainBelow = 0.0;
    double healFrom = 0.0;
    double healTo = 0.0;
    double blisterAbove = 0.0;
};

/// One axle's compound, its tables and what is derived from them
struct TyreRuntime {
    TyresCompoundData data;
    Lut thermal;
    std::optional<Lut> camberLut;
    Lut pressureSpring;
    double tanPeakAngle = 0.0;
    double pKy2 = 0.0;
    double peakForceY0 = 0.0;
    double peakSlipRatio = 0.0;
    double nominalPeakBrakeSlip = 0.0;
    double nominalPeakDriveSlip = 0.0;
    double b = 0.0;
    double c = 0.0;
    bool useFalloff = false;
    double falloffLevel = 0.0;
    double falloffSlope = 0.0;
    double camberThrustLimit = 0.0;
    double fz0 = 0.0;
    std::optional<Lut> dyCurve;
    std::optional<Lut> dxCurve;
    double brakeDxMod = 0.0;
    GrainThresholds grain;
    std::optional<BrushTyre> brush;
    std::array<double, 2> peakWindowC{};
    double dryOverheatSensitivity = 0.0;
    double thermalSize = 0.0;
    std::optional<Lut> wearCurve;
    double wearOutKm = 0.0;
    double wearCliff = 0.0;
    double heatHistoryLoss = 0.0;
    Slide v4Slide;
    CureParams v4Cure;
    TyreLayers layers;
    RimGas rimGas;
};
TyreRuntime createTyreRuntime(const TyresCompoundData& compound, bool rear);
/// The slide of a compound on a dry road (lc-sim's `Slide::dry`)
Slide drySlideOf(const TyresCompoundData& td);
double wearCliffShare(std::optional<std::span<const std::array<double, 2>>> curve);
std::array<double, 2> gripCurvePeakWindowC(std::span<const std::array<double, 2>> curve);
enum class TyreAxis { X, Y };
double tyrePeakMu(const TyreRuntime& t, double fz, TyreAxis axis);
double tyreCorneringStiffnessLoadFactor(const TyreRuntime& t, double fz);
double tyrePeakSlipTan(const TyreRuntime& t, double fz);
double tyreCarcassStiffnessFactor(const TyresThermalPatchData& th, double carcassC);
GrainThresholds tyreGrainThresholdsC(const std::array<double, 2>& optimalTempC);
double tyrePressureGrip(const TyresPressureData& p, double psi);
double tyreSlipCurve(const TyreRuntime& t, double s);
struct CombinedSlip {
    double fx = 0.0;
    double fy = 0.0;
    double sx = 0.0;
    double sy = 0.0;
};
void combinedSlipForces(const TyreRuntime& t, const TyresModelData& model, double sx, double sy,
                        CombinedSlip& out);
double defaultColdPressurePsi(const TyresCompoundData& t);
struct ManagementLuts {
    Lut deployAbove;
    Lut superclipBelow;
};
std::optional<ManagementLuts> managementLuts(const PerformanceModeData& m);

// config_ext.rs
bool racesOnBlankets(const TyresPressureData& p);
double blanketTempC(const TyresCompoundData& t);
double lutPeakPowerW(std::span<const std::array<double, 2>> lut);
double turboSteadyBoost(const TurboData& turbo, double rpm);
double turboBoostAsked(const TurboData& turbo, double rpm, double plate);
bool suspensionSupportsHeave(SuspensionType kind);

} // namespace lcd::v4
