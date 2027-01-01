#pragma once

// The player's driver layer at 500 Hz on V4, between the devices and the car (lc-ai's `driver_aids.rs`,
// upstream's `F12026CarSim.driverCommand`): the steering assist for the keys and the pad
// (`steering-assist.ts`, its keyboard ramp `keyboard-steer.ts`), the rack's rim-rate limit, the two-stage
// traction control on the one TC scale and the four-channel ABS on the one ABS scale, as `electronicAids`
// runs them for the driver's dials.
//
// The TC goes out through `VehicleInputs::ignitionCut` (a road car's through the throttle), the ABS through
// `brakeWheelScale`; the brake pedal passes through. Every transcendental is exact (`core/exact_math`),
// Math.sign, Math.round and Math.max/min keep their JavaScript meaning. Steering + = right, yaw rate + =
// right, body lateral velocity + = left.
//
// `DriverAidsConfig::fromJson` reads both of the Rust's shapes: the web's version 1 (any of `version`,
// `levels`, `steering`, `car`) and the flat form; see `driver_aids.rs`' own notes for their fields.
#include "v4/car_state.hpp"

#include <array>
#include <optional>
#include <string>

namespace lcd::v4 {

inline constexpr double kDriverAidsVersion = 1.0;
inline constexpr double kDriverRimSpeedDegS = 900.0;
inline constexpr double kDefaultRimSteerRatio = 12.6;
inline constexpr double kDefaultPadLateralMu = 1.75;
/// The keyboard's self-steer slider when the player leaves it unset, on V4: 0.7, not the slider's 0.5
inline constexpr double kV4KeyboardSelfSteerStrength = 0.7;
/// TC levels 1 to 12 as shares of the tyre's peak drive slip (V3's; V4 has its own), and ABS's of the brake
/// slip
inline constexpr std::array<double, 12> kTcLevelPeakShare{2.0,  1.3,  0.88, 0.81, 0.75, 0.69,
                                                          0.63, 0.58, 0.53, 0.49, 0.45, 0.42};
inline constexpr std::array<double, 12> kAbsLevelPeakShare{1.6, 1.2,  0.98, 0.93, 0.88, 0.84,
                                                           0.8, 0.76, 0.72, 0.68, 0.64, 0.6};
/// The automatic box's downshift by drive
inline constexpr double kDriveDownshiftPowerGain = 1.1;
inline constexpr double kDriveDownshiftHoldS = 1.5;
inline constexpr double kDriveDownshiftAfterDownshiftS = 0.5;

/// One device's assist as the assist uses it
struct DeviceAssist {
    double selfSteerResponse = 0.0;
    double dampingStrength = 0.0;
    double maxSelfSteerAngleDeg = 0.0;
    double maxDynamicLimitReduction = 0.0;
    double countersteerResponse = 0.0;
    double targetSlip = 0.0;
    double rateIncreaseWithSpeed = 0.0;
};

/// One device's sliders, each held to its range when resolved
struct DeviceAssistTuning {
    double selfSteerStrength = 0.5;
    double dampingStrength = 0.5;
    double speedSensitivity = 0.5;
    double slipLimitMargin = 0.0;
    double maxSelfSteerAngleDeg = 25.0;

    DeviceAssistTuning sanitized() const;
    /// The sliders as the assist's coefficients
    DeviceAssist resolve(bool keyboard) const;
};

struct ControllerAssist {
    DeviceAssist assist;
    double steeringRate = 1.0;
    /// 0..1: a steer correction against the swing of the yaw rate at speed
    double padYawSteady = 0.0;
    /// How much quicker the stick's smoother returns toward centre than it turns in
    double padReturnRatio = 1.0;
    /// 0..1: in a slide the stick is a hand on a real wheel
    double padFreeWheel = 0.0;
    bool padPure = false;
    std::optional<double> padTargetSlip;
};

struct KeyboardAssist {
    DeviceAssist assist;
    double riseScale = 1.0;
    double returnScale = 1.0;
    double sensitivity = 1.0;
};

struct KeyboardSteerProfile {
    double lowSpeedRate = 1.18;
    double highSpeedRate = 0.78;
    double returnRate = 1.1;
    /// The steer-in speed at `speedMs`, eased geometrically between the two rates
    double speedRate(double speedMs) const;
};

/// The ramp speeds for the player's ramp times and sensitivity: rise, return, sensitivity
std::array<double, 3> keyboardRampScales(double riseS, double returnS, double sensitivity);

/// The TC's and ABS's gains
struct AidControl {
    double tcStageASlip = 0.03;
    double tcStageACut = 0.25;
    double tcStageBSlope = 1.6;
    double tcStageBSlopeTc2 = 3.2;
    double tcFloor = 0.18;
    double tcFloorPerTc2 = 0.011;
    double tcSlipMaxWeight = 0.65;
    double tcSlipMeanWeight = 0.35;
    double tcReleaseShare = 0.24;
    /// gain, from
    std::array<double, 2> tcWetSlide{0.22, 0.45};
    double absGain = 12.5;
    double absFloor = 0.08;
    double absApplyShare = 0.65;
    double absReleaseShare = 0.16;
    double absAnticipationS = 0.016;
};

/// The car's electronics as the driver's TC and ABS read them
struct Electronics {
    std::optional<std::array<double, 12>> tcLevels;
    std::optional<double> tc1PeakShare;
    /// The car's own ABS table, the autopilot's: kept, not read by the driver's ABS
    std::optional<std::array<double, 12>> absLevels;
    double tcRateHz = 130.0;
    double absRateHz = 240.0;
    /// gain, exponent, floor
    std::array<double, 3> tcLateralTightening{0.14, 1.3, 0.42};
    /// gain, from
    std::optional<std::array<double, 2>> tcDryRearSlide;
    /// full at rim degrees, floor
    std::optional<std::array<double, 2>> tcSteerTightening;
    /// gain, deadband (rad), floor
    std::array<double, 3> absRearSlipAngleGuard{1.4, 0.03, 0.72};
    AidControl control;
    bool tcStyleRoad = false;
};

/// The player's driver layer for one car
struct DriverAidsConfig {
    DriverAidsConfig();
    /// From either JSON shape; throws `std::runtime_error` naming the field that is wrong
    static DriverAidsConfig fromJson(const std::string& json);

    /// Off: the car drives on the raw inputs
    bool enabled = false;
    /// The stick goes through the assist; the keys always do
    bool gamepadAssist = true;
    double tcLevel = 0.0;
    double tc2Level = 1.0;
    std::optional<double> tcSlipAngleLevel;
    double absLevel = 0.0;
    std::optional<bool> autoShift;
    std::optional<bool> autoClutch;
    double rimSpeedDegS = kDriverRimSpeedDegS;
    double steerRatio = kDefaultRimSteerRatio;
    std::optional<double> rimLockDeg;
    double padLateralMu = kDefaultPadLateralMu;
    bool factoryTc = true;
    bool factoryAbs = true;
    bool enduranceAbsMaps = false;
    bool tcSlipAngleDial = false;
    Electronics electronics;
    ControllerAssist controller;
    KeyboardAssist keyboard;
    std::optional<KeyboardSteerProfile> keyboardSteer;
    /// The keyboard's sliders when its self-steer was left unset: on V4 the assist is resolved from these
    /// with `kV4KeyboardSelfSteerStrength`
    std::optional<DeviceAssistTuning> keyboardUnsetSelfSteer;
};

/// The tyres' slip per axle as the assist reads it
struct AxleSlip {
    double frontSlipDeg = 0.0;
    double frontNdSlip = 0.0;
    double rearNdSlip = 0.0;
    /// The rears' peak slip angle (0: not known, the fronts' stands in)
    double rearPeakDeg = 0.0;
    double frontSlipRatioAbs = 0.0;
    bool frontOnRoad = false;
    bool frontGrounded = false;
};

enum class SteeringSource : std::uint8_t { Keyboard, Controller, Direct };

/// The player's steering devices for a step: none is a device the player has not got
struct SteeringInputs {
    std::optional<double> analog;
    std::optional<double> pad;
    std::optional<double> keys;
    double steerLeft = 0.0;
    double steerRight = 0.0;
    /// `analog` is a wheel's rim: it reaches the rack at the hands' own speed
    bool rim = false;
};

/// The raw device fields of an input frame
struct DriverDevices {
    double steer = 0.0;
    double padSteer = 0.0;
    double kbSteer = 0.0;
    double steerLeft = 0.0;
    double steerRight = 0.0;
    bool rim = false;
    SteeringInputs steeringInputs(std::optional<SteeringSource> last) const;
};

/// The car as the assist reads it
struct AssistCarState {
    double vxMs = 0.0;
    /// + left
    double vyMs = 0.0;
    /// + right
    double yawRateRadS = 0.0;
    double cgToFrontAxleM = 0.0;
    double cgToRearAxleM = 0.0;
    double wheelbaseM = 0.0;
    double maxSteerAngleRad = 0.0;
    double frontPeakSlipRad = 0.0;
    double brake = 0.0;
    double maxLateralAccel = 0.0;
    AxleSlip slip;
    double frontComplianceRad = 0.0;
    double wetness = 0.0;
    /// V4's car: a held key gives way to the rears
    bool rearsLimitKeys = false;
};

/// Toward a target at a rate proportional to the distance left, blended with a constant rate by `linearity`
struct SmoothTowards {
    double state = 0.0;
    double rate = 0.0;
    double linearity = 0.0;
    double range = 0.0;
    double start = 0.0;
    static SmoothTowards make(double rate, double linearity, double min, double max, double start) {
        return {start, rate, linearity, max - min, start};
    }
    double get(double target, double dt, double rateMult);
    void reset() { state = start; }
};

/// The fronts' peak slip angle, learned while cornering
struct PeakSlipEstimator {
    SmoothTowards smoother = SmoothTowards::make(0.12, 0.05, 0.0, 15.0, 0.0);
    double baseDeg = std::numeric_limits<double>::quiet_NaN();
    double fastLearningS = 0.0;
    double update(double baseDeg, const AxleSlip& slip, double initial, double fwdMs, double dt);
    double updateLive(double baseDeg, const AxleSlip& slip, double initial, double fwdMs, double dt);
    void learn(const AxleSlip& slip, double initial, double fwdMs, double dt);
};

class SteeringAssist {
public:
    std::optional<SteeringSource> source() const { return source_; }
    /// Back to centre with no slide in progress; the learned peak slip and the device kept
    void reset();
    /// The player's steering for one step (-1..1, + right); `car` is read only when the assist steers
    template <class CarOf>
    double steer(const SteeringInputs& inputs, double brake, bool controllerAssist,
                 const DriverAidsConfig& cfg, CarOf car, double dt);

private:
    friend class DriverAids;
    SteeringSource pickSource(double keys, const SteeringInputs& inputs) const;
    double update(double stick, double keys, SteeringSource source, const AssistCarState& car,
                  const DriverAidsConfig& cfg, double dt);
    std::array<double, 3> rearLimit(double outward, double rearAngle, double speed, double peakDeg, bool keys,
                                    bool on, double dt);
    double pedalSlide(double sideways, double slip, double dt);
    double yawSteadying(const AssistCarState& car, double steer, double level, double speed, double lockDeg,
                        double absStick, double dt);
    double steerStart(const SteeringInputs& inputs, bool controllerAssist, SteeringSource& source,
                      double& keys);

    std::optional<SteeringSource> source_;
    bool engaged_ = false;
    SmoothTowards keyboard_ = SmoothTowards::make(7.0, 1.0, -1.0, 1.0, 0.0);
    SmoothTowards steering_ = SmoothTowards::make(7.0, 0.13, -1.0, 1.0, 0.0);
    SmoothTowards absSteering_ = SmoothTowards::make(7.0, 0.13, -1.0, 1.0, 0.0);
    SmoothTowards selfSteer_ = SmoothTowards::make(7.0, 0.13, -1.0, 1.0, 0.0);
    SmoothTowards limit_ = SmoothTowards::make(11.0, 0.01, 0.0, 32.0, 32.0);
    SmoothTowards grounded_ = SmoothTowards::make(4.0, 1.0, 0.0, 1.0, 1.0);
    SmoothTowards counterIndicator_ = SmoothTowards::make(12.0, 1.0, 0.0, 1.0, 0.0);
    SmoothTowards slideCatch_ = SmoothTowards::make(12.0, 1.0, 0.0, 1.0, 0.0);
    PeakSlipEstimator peakSlip_;
    PeakSlipEstimator padPeak_;
    std::size_t padTyreIndex_ = 0;
    double yawWashed_ = 0.0;
    double steerWashed_ = 0.0;
    double sliding_ = 0.0;
    double handsOff_ = 0.0;
    /// Target, front travel, free share and stick alignment while catching a slide
    std::optional<std::array<double, 4>> counterRim_;
    std::optional<double> counterDemand_;
    std::optional<double> rearLast_;
    double rearRate_ = 0.0;
    double pedalSlide_ = 0.0;
};

/// What the layer did on its last step, for the HUD
struct DriverAidsActivity {
    double tcCut = 1.0;
    double absCut = 1.0;
    bool tcActive() const { return tcCut < 0.98; }
    bool absActive() const { return absCut < 0.98; }
};

/// One car's driver layer: its settings and its controllers' state
class DriverAids {
public:
    /// The layer for `config` on `v`, from rest, and its gearbox automation onto the car
    DriverAids(DriverAidsConfig config, VehiclePhysics& v);

    /// After a placement: the controllers and the pad's learning reset
    void reset(const VehiclePhysics& v);
    void syncGearbox(VehiclePhysics& v) const;
    std::optional<SteeringSource> source() const { return assist_.source(); }
    DriverAidsActivity activity() const { return {tcCut_, absCut_}; }
    /// Before the car's step: its velocity, for the acceleration the TC and ABS read after it
    void beforeStep(const VehiclePhysics& v);
    void afterStep(const VehiclePhysics& v, double dt);
    /// The automatic box's downshift by drive, before the car's step; true when it shifted
    bool driveDownshift(VehiclePhysics& v, const VehicleInputs& vin, double h);
    /// The player's inputs for one step through the assist, the rim's rate and the TC and ABS
    VehicleInputs command(const VehiclePhysics& v, const VehicleInputs& raw, const DriverDevices& devices,
                          double lastSteer, double h);

    DriverAidsConfig config;

private:
    double rimLockDeg(const VehiclePhysics& v) const;
    double rimSpeedDegS() const;
    double turnRim(double want, double lock, double h) const;
    static AssistCarState assistState(const VehiclePhysics& v, double brake, double padLateralMu);
    double tcTarget(const VehiclePhysics& v, std::size_t level) const;
    double tcShare(std::size_t level) const;
    struct Aids {
        double throttle;
        double ignitionCut;
        std::array<double, 4> brakeScale;
    };
    Aids electronicAids(const VehiclePhysics& v, double throttleIn, double brake, double lastSteer, double h);

    SteeringAssist assist_;
    double steerCmd_ = 0.0;
    double tcCut_ = 1.0;
    double tcTrim_ = 0.0;
    double absCut_ = 1.0;
    std::array<double, 4> absWheelCut_{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> absWheelOutCut_{1.0, 1.0, 1.0, 1.0};
    double absPulsePhase_ = 0.0;
    std::array<double, 4> prevWheelOmega_{};
    double lastAxMs2_ = 0.0;
    double lastAyMs2_ = 0.0;
    std::array<double, 3> velocityBefore_{};
    double driveHoldS_ = 0.0;
    bool wasBraking_ = false;
    double cornerHoldS_ = 0.0;
    bool brakedOrCornered_ = false;
};

template <class CarOf>
double SteeringAssist::steer(const SteeringInputs& inputs, double brake, bool controllerAssist,
                             const DriverAidsConfig& cfg, CarOf car, double dt) {
    SteeringSource source{};
    double keys = 0.0;
    const double direct = steerStart(inputs, controllerAssist, source, keys);
    if (!engaged_)
        return direct;
    return update(inputs.pad.value_or(0.0), keys, source, car(brake), cfg, dt);
}

} // namespace lcd::v4
