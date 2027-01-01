#pragma once

#include "v4/car_config.hpp"

#include <optional>
#include <string_view>
#include <utility>
#include <vector>

/// Small laws of lc-sim that the V4 car steps (upstream revision 10): `suspension_compliance.rs`,
/// `sim_realism.rs`, `kerb_hits.rs`, `stall_controller.rs`, `straight_mode_zones.rs`
namespace lcd::v4 {

// suspension_compliance.rs
constexpr double kSuspensionComplianceTauS = 0.015;
struct AxleComplianceCoefficients {
    double camberRadPerN = 0.0;
    double latToeRadPerN = 0.0;
    double longToeRadPerN = 0.0;
    bool active = false;
};
struct WheelComplianceState {
    double camberComplianceRad = 0.0;
    double rearToeComplianceRad = 0.0;
};
AxleComplianceCoefficients resolveAxleCompliance(const AxleSuspensionData& spec, bool isFront);
void stepWheelCompliance(WheelComplianceState& state, const AxleComplianceCoefficients& coeff, bool isLeft,
                         double fx, double fy, double h);

// sim_realism.rs
struct SimRealismFlags {
    double tyreWearScale = 0.0;
    double thermalGripScale = 0.0;
    bool fuelUse = false;
    bool coldGarageStart = false;
    double wetSeverity = 0.0;
};
enum class SimRealism { Casual, Standard, Full };
constexpr SimRealismFlags kCasualRealism{0.0, 0.25, false, false, 0.5};
constexpr SimRealismFlags kStandardRealism{1.0, 0.5, false, false, 0.75};
constexpr SimRealismFlags kFullRealism{1.0, 1.0, false, true, 1.0};
SimRealismFlags flagsOf(SimRealism r);
std::string_view nameOf(SimRealism r);
double realismThermalGrip(double thermal, const SimRealismFlags& flags);

// kerb_hits.rs
constexpr double kKerbHitTauS = 0.02;
constexpr double kKerbHitFastTauS = 0.002;
constexpr double kKerbHitFullShare = 0.5;
constexpr double kKerbHitFeltShare = 0.25;
constexpr double kKerbHitCountShare = 0.15;
constexpr double kKerbHitLevelTauS = 0.06;
constexpr double kKerbHitRateHoldS = 0.25;
constexpr double kKerbFeelFullLevel = 0.8;
struct KerbHitState {
    double loadFastN = 0.0;
    double loadMeanN = 0.0;
    double hitN = 0.0;
    double hitPowN2 = 0.0;
    double hitRateHz = 0.0;
    double sinceHitS = 1.0;
    bool armed = true;
    double sinceFeltS = 1.0;
    double feltRun = 0.0;
    bool feltArmed = true;
};
void stepKerbHit(KerbHitState& s, double fzN, bool grounded, double staticN, double h);
double rawKerbHitLevel(const KerbHitState& s, double staticN);
double kerbHitLevel(const KerbHitState& s, double staticN);

// stall_controller.rs
constexpr double kClutchBiteStart = 0.85;
constexpr double kClutchBiteLock = 0.18;
constexpr double kEngineStallDelayS = 0.12;
constexpr double kEngineRestartCrankS = 0.45;
double clutchPedalEngagement(double pedal);
double stallSpeedRpm(double idleRpm);
double stallSpeedRadS(double idleRpm);
struct StallStepInput {
    double dt = 0.0;
    bool inGear = false;
    double engage = 0.0;
    double clutchPedal = 0.0;
    double throttle = 0.0;
    double engineOmega = 0.0;
    double wheelSideForwardOmega = 0.0;
    double idleOmega = 0.0;
    double stallOmega = 0.0;
};
class StallController {
public:
    bool stalled() const { return stalled_; }
    double lowRpmTimerS() const { return lowRpmTimerS_; }
    double restartTimerS() const { return restartTimerS_; }
    void reset() { *this = StallController{}; }
    double recoverIfAuto(double engineOmega, double idleOmega);
    double step(const StallStepInput& i);

private:
    bool stalled_ = false;
    double lowRpmTimerS_ = 0.0;
    double restartTimerS_ = 0.0;
};

// straight_mode_zones.rs
struct LapWindow {
    double start = 0.0;
    double end = 0.0;
    bool operator==(const LapWindow&) const = default;
};
constexpr double kStraightMaxCurvature = 1.0 / 800.0;
constexpr double kStraightMinM = 250.0;
constexpr double kStraightKinkMaxM = 100.0;
constexpr double kStraightKinkMinRadiusM = 500.0;
constexpr double kStraightNoticeM = 150.0;
constexpr double kFlapPressReachM = 250.0;
constexpr double kFlapPressMaxWaitS = 12.0;
constexpr double kLowGripZoneDelayM = 50.0;
bool inLapWindowOf(double p, double start, double end);
bool inDelayedLapWindow(double p, double start, double end, double delay);
std::vector<LapWindow> mergeLapWindows(const std::vector<LapWindow>& windows);
std::optional<std::pair<LapWindow, double>> lapWindowFor(double p, const std::vector<LapWindow>& windows,
                                                         double lapM, double reachM);

} // namespace lcd::v4
