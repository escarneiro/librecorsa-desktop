#pragma once

#include "v4/car_config.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <optional>

/// lc-sim's automatic gearbox (`auto_gearbox.rs`), steering torque (`steering_torque.rs`) and wet tyres
/// (`wet_tyres.rs`), upstream revision 10
namespace lcd::v4 {

// auto_gearbox.rs
struct BrakeDownshift {
    double rpm = 0.0;
    double pedal = 0.0;
    double gapS = 0.0;
};
struct AutoShiftSchedule {
    double upshiftRpm = 0.0;
    double limiterRpm = 0.0;
    double downshiftRpm = 0.0;
    double lugRpm = 0.0;
    double downshiftMarginRpm = 0.0;
    double upshiftMaxBrake = 0.0;
    double liftThrottle = 0.0;
    std::optional<double> downshiftHoldS;
    std::optional<BrakeDownshift> brakeDownshift;
    bool upshiftWhileSpinning = false;
};
struct AutoShiftInput {
    int gear = 1;
    int topGear = 1;
    double engineRpm = 0.0;
    double roadRpm = 0.0;
    double lowerGearRpm = 0.0;
    bool clutchClosed = true;
    double throttle = 0.0;
    double brake = 0.0;
    double sinceUpshiftS = std::numeric_limits<double>::infinity();
    double sinceDownshiftS = std::numeric_limits<double>::infinity();
    bool drivenGrounded = true;
    bool drivenSpinning = false;
};
constexpr double kManualOverrideS = 1.0;
class ManualShiftOverride {
public:
    std::int8_t dir() const { return dir_; }
    int gear() const { return gear_; }
    double timerS() const { return timerS_; }
    void shifted(std::int8_t dir, int gear);
    void tick(double dt);
    void clear() { *this = ManualShiftOverride{}; }
    bool holds(std::int8_t dir, const AutoShiftInput& car, bool needed);
    bool operator==(const ManualShiftOverride&) const = default;

private:
    void settle(const AutoShiftInput& car);
    std::int8_t dir_ = 0;
    int gear_ = 0;
    double timerS_ = 0.0;
};
/// +1 up, -1 down, 0 stay
std::int8_t autoShift(const AutoShiftInput& car, const AutoShiftSchedule& schedule,
                      ManualShiftOverride& over);

// steering_torque.rs
using Vec3a = std::array<double, 3>;
constexpr double kPatchHalfWidthShare = 0.42;
constexpr double kPatchTwistDampingS = 0.03;
double contactHalfLengthM(double radiusM, double deflectionM);
double brushTrailShare(double u);
double rackTrailShare(double u, bool linearRackTrail);
double spinFrictionArmM(double a, double b);
double patchTwistStiffness(double cfa, double cfk, double sigmaY, double sigmaX, double a, double b);
double stepPatchTwist(double twistRad, double dPsiRad, double rollDistM, double a, double maxTwistRad);
struct KingpinGeometry {
    double kpiRad = 0.0;
    double casterRad = 0.0;
    double casterTrailM = 0.0;
    double scrubRadiusM = 0.0;
};
struct TyreLoads {
    double fx = 0.0;
    double fy = 0.0;
    double fz = 0.0;
    double mz = 0.0;
    double mx = 0.0;
};
double kingpinMomentNm(const Vec3a& ex, const Vec3a& ey, const Vec3a& ez, const Vec3a& n, const Vec3a& fw,
                       const Vec3a& lw, double inboardSign, double steerRad, double loadedRadiusM,
                       const KingpinGeometry& kin, const TyreLoads& loads);
double driverRackTorqueNm(double rackKingpinNm, double speedMs, const PowerSteeringData* ps);

// wet_tyres.rs
inline const WetTyreTraits kSlickTraits{1.0, 0.54, 0.42, 0.0, 0.0, 1.0, 1.0, 0.5};
constexpr double kDampMm = 0.08;
constexpr double kWetMm = 0.5;
constexpr double kRearFlapWetThreshold = 0.25;
bool isRearFlapAllowedInWet(double wetness);
double wetnessFromWater(double waterMm);
double aquaplaneFactor(const WetTyreTraits& traits, double waterMm, double speedMs, double wear);
double wetGripFactor(const WetTyreTraits& traits, double waterMm, double speedMs, double severity,
                     double wear);
double wetPneumaticTrailScale(const WetTyreTraits& traits, double waterMm, double speedMs, double wear);
double hydrodynamicDragN(double waterMm, double speedMs, double tyreWidthM, double fzN);
double evaluateWlfGripMultiplier(const WetTyreTraits& traits, double surfaceTempC, double slipSpeedMs,
                                 double fzN, double wetness);
double dynamicBristleRelaxationScale(double fzN, double fzRefN, double wetness);
double surfaceWetMultiplier(double wetFriction, double wetness, double severity);
double wetWearScale(const WetTyreTraits& traits, double wetness);
double wetHeatScale(const WetTyreTraits& traits, double wetness);
double wetRoadCoolingWK(double wetness, double speedMs);
double wetExternalGasCoolingWK(double wetness, double speedMs);
double rimWetEnvironmentCoolingWK(double wetness, double speedMs);

} // namespace lcd::v4
