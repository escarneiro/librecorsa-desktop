#pragma once

#include "v4/brakes.hpp"
#include "v4/car_config.hpp"

#include <array>
#include <optional>
#include <span>

/// V4's own parts of the car (lc-sim's `v4/`, upstream revision 10): the masses and inertias the body carries
/// (`mass_v4`), brake-by-wire's engine spin (`brake_by_wire_v4`), the air past the 4D map's yaw edge
/// (`aero_yaw`), the iron disc's heat (`brake_disc_v4`) and the wake left behind as parcels (`wake_v4`)
namespace lcd::v4 {

// mass_v4.rs
enum class InertiaFigure { Body, WholeCar, BodyWithHubYaw };
struct MassFigures {
    bool wholeCarBalance = false;
    InertiaFigure inertia = InertiaFigure::Body;
};
struct MassV4 {
    std::array<double, 2> sprung{};
    std::array<std::array<double, 2>, 2> hubs{};
    std::array<double, 3> inertia{};
};
MassV4 massV4(const ChassisData& ch, MassFigures figures, double fuelKg, const std::array<double, 2>& radiusM,
              double raisedM);

// brake_by_wire_v4.rs
constexpr double kMaxOverDemand = 1.2;
struct SpinInput {
    double decelMs2 = 0.0;
    double forwardMs = 0.0;
    double clutch = 0.0;
    double ratio = 0.0;
    double engineInertia = 0.0;
    double radiusM = 0.0;
};
struct EngineSpin {
    double slowingMs2 = 0.0;
    double clutchIn = 0.0;
    double step(double h, const SpinInput& inp);
    bool operator==(const EngineSpin&) const = default;
};
double rearDiscNm(double demand, double driveline, double spin);
double absHold(double brake, const std::array<double, 2>& scale, const std::array<double, 2>& pressure);

// aero_yaw.rs
constexpr double kYawMaxRad = 15.0 * 3.141592653589793 / 180.0;
constexpr double kSinEdge = 0.25881904510252074;
double airYawRad(double vF, double vSide);
inline bool pastEdge(double yawRad) {
    return yawRad > kYawMaxRad || -yawRad > kYawMaxRad;
}
struct SidePastEdge {
    double sideN = 0.0;
    double z = 0.0;
};
SidePastEdge sidePastEdge(double yawRad, double edgeSideN, double edgeDragN, double dragN, double edgeZ,
                          double midZ);

// brake_disc_v4.rs
constexpr BrakeDiscSize kDefaultFrontDisc{390.0, 36.0, true, std::nullopt};
constexpr BrakeDiscSize kDefaultRearDisc{355.0, 32.0, true, std::nullopt};
struct IronDisc {
    double diameterM = 0.0;
    double ringInnerM = 0.0;
    bool vented = false;
    double duct = 0.0;
    double massKg = 0.0;
    double faceAreaM2 = 0.0;
    double vaneAreaM2 = 0.0;
    double vaneHydraulicDiameterM = 0.0;
    double vaneLengthM = 0.0;
    double gSurfCoreWk = 0.0;

    static IronDisc of(const BrakeDiscSize& s);
    double faceH(double v, double filmC) const;
    double vaneInletSpeed(double omega, double vDuct) const;
    double vaneH(double vIn, double filmC) const;
};
void stepIronDiscV4(BrakeDiscState& state, const IronDisc& disc, double frictionTorqueNm,
                    double wheelOmegaRadS, double airSpeedMs, double ambientC, double dt, double garageDuct,
                    double wetness, std::optional<BrakePadMuCurve> padCurve);

// wake_v4.rs
constexpr std::size_t kWakeNodes = 40;
constexpr unsigned kWakeEmitSteps = 25;
struct DirtyAirV4 {
    double loss10m = 0.0;
    double decayM = 0.0;
    double loss(double ds) const;
    static std::array<double, 2> split(double loss);
};
struct WakeEmitterV4 {
    double x = 0.0;
    double z = 0.0;
    double fwdX = 0.0;
    double fwdZ = 0.0;
    double speedMs = 0.0;
    double cdA = 0.0;
    double clA = 0.0;
    std::optional<DirtyAirV4> dirtyAir;
};
struct WakeParcel {
    double x = 0.0;
    double z = 0.0;
    double fwdX = 0.0;
    double fwdZ = 0.0;
    double speedMs = 0.0;
    double ageS = 0.0;
    double rM = 0.0;
    double cdA = 0.0;
    double clA = 0.0;
};
struct LagrangianWakeTrail {
    std::array<WakeParcel, kWakeNodes> nodes{};
    std::size_t head = 0;
    std::size_t count = 0;
    unsigned steps = 0;
    WakeEmitterV4 emitter;
    bool live = false;

    void clear() { *this = LagrangianWakeTrail{}; }
    const WakeParcel& parcel(std::size_t k) const {
        return nodes[(head + 2 * kWakeNodes - 1 - k) % kWakeNodes];
    }
    void step(const WakeEmitterV4& e, const std::array<double, 2>& wind, double dt);
    void stepLeft(const std::array<double, 2>& wind, double dt);
};
struct WakeSampleV4 {
    double dragMultiplier = 1.0;
    double frontDownforceMultiplier = 1.0;
    double rearDownforceMultiplier = 1.0;
    double coolingAirflowMultiplier = 1.0;
    double wakeIntensity = 0.0;
    double sprayIntensity = 0.0;
    bool operator==(const WakeSampleV4&) const = default;
};
struct TrailHit {
    double tow = 0.0;
    double df = 0.0;
    double classLoss = 0.0;
    double spray = 0.0;
    double dsM = 0.0;
    double lateralM = 0.0;
};
TrailHit trailHit(const LagrangianWakeTrail& t, const std::array<double, 2>& p);
WakeSampleV4 sampleWakeField(std::size_t carIdx, const std::array<double, 2>& posXz,
                             const std::array<double, 2>& fwdXz, double speedMs,
                             std::span<const LagrangianWakeTrail> trails, std::size_t count, double wetness);

} // namespace lcd::v4
