#pragma once

#include "v4/car_config.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

/// The air's road frame (lc-sim's `aero_road_frame.rs`, upstream revision 10): ride heights over a banked
/// road, the body's roll against it, the side force of a yawed body, and the lag of the wings' lift
namespace lcd::v4 {

using Vec3a = std::array<double, 3>;

struct WheelRoadContact {
    bool grounded = false;
    Vec3a hardpointWorld{};
    Vec3a groundNormal{};
};
struct AeroSideForceParams {
    double slopeArea = 0.0;
    double posZ = 0.0;
    double posY = 0.0;
};
struct WingAeroLagState {
    bool initialized = false;
    std::vector<double> wingClA;
    double bodyFrontClA = 0.0;
    double bodyRearClA = 0.0;
    double dragCdA = 0.0;
    double dragMomentCdAY = 0.0;
};
constexpr double kWingAeroAttachedShare = 0.22;

/// The pickup's height over its axle's road, and that road's normal
std::pair<double, Vec3a> axleRoadClearance(const Vec3a& pickup, const WheelRoadContact& wL,
                                           const WheelRoadContact& wR, double gL, double gR);
double roadRelativeRollRad(const Vec3a& ex, const Vec3a& nFront, const Vec3a& nRear);
double roadNormalStrutScale(bool grounded, const Vec3a& g, const Vec3a& ey, double upY);
AeroSideForceParams resolveAeroSideForceParams(const AeroData& aero, const ChassisData& chassis);
/// The side force (N) and its vector
std::pair<double, Vec3a> evaluateAeroSideForce(const Vec3a& air, const Vec3a& omega, const Vec3a& ex,
                                               const Vec3a& ey, const Vec3a& ez, double airDensity,
                                               const AeroSideForceParams& params);
WingAeroLagState createWingAeroLagState(std::size_t wingCount);
void resetWingAeroLagState(WingAeroLagState& state);
double convectiveAeroLagAlpha(double h, double wheelbaseM, double airspeedMs);
double wagnerAeroBlend(double target, double lagged);

} // namespace lcd::v4

// aero_wake.rs: the tow and the dirty air behind other cars
namespace lcd::v4 {

struct WakeEmitterCar {
    double sMeters = 0.0;
    double lateralOffsetM = 0.0;
    double speedMs = 0.0;
};
struct AeroWakeState {
    double dragMultiplier = 1.0;
    double frontDownforceMultiplier = 1.0;
    double rearDownforceMultiplier = 1.0;
    double totalDownforceMultiplier = 1.0;
    double copFrontShiftPct = 0.0;
    double wakeIntensity = 0.0;
    double sprayIntensity = 0.0;
    bool operator==(const AeroWakeState&) const = default;
};
constexpr AeroWakeState kCleanAirWakeState{};
constexpr double kTowDragCut = 0.22;
constexpr double kTowDecayM = 46.0;
constexpr double kWakeReachM = 130.0;
constexpr double kTowHalfWidthM = 1.35;
constexpr double kTowSpread = 0.03;
AeroWakeState evaluateAeroWakeDeficit(double myS, double myLatOffsetM, double mySpeedMs,
                                      const std::vector<WakeEmitterCar>& emitters, double trackLengthM,
                                      std::optional<std::size_t> skipIndex, double roadWetness);
double evaluateRollAeroFactor(double rollRad);
struct RelativeAirspeed {
    double vxAirMs = 0.0;
    double vyAirMs = 0.0;
    double airspeedMs = 0.0;
    double airspeedSq = 0.0;
    double aeroBetaRad = 0.0;
};
void computeRelativeAirspeed(double vxBodyMs, double vyBodyMs, double carHeadingRad, double windWorldXMs,
                             double windWorldZMs, RelativeAirspeed& out);

} // namespace lcd::v4
