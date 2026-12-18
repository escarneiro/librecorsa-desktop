#pragma once

#include "core/vector3.hpp"

#include <array>
#include <optional>

/// What the road does to the steering (the web's `steering-torque.ts`): the moment of the front tyres' forces
/// about their kingpins, the twist of a tyre turned on the spot, and the power steering
namespace lcd {

/// The tread's half width as a share of the tyre's
inline constexpr double kHalfTreadShare = 0.42;
/// Of the twisted rubber (s)
inline constexpr double kTwistDamping = 0.03;

/// Half the length of the contact patch of a tyre pressed `deflection` into the road (m)
double patchHalfLength(double radius, double deflection);

/// The distance behind the patch's middle at which the side force acts, as a share of that without slip: for
/// the steering only. `slip` is 1 where the whole patch slides.
double steeringTrail(double slip);

/// The mean distance of a patch's rubber from its middle, which friction has to turn it (m)
double spinFrictionArm(double halfLength, double halfWidth);

/// For `twistStiffness`
struct TwistingPatch {
    /// N/rad
    double corneringStiffness = 0.0;
    /// N for a slip of 1
    double slipStiffness = 0.0;
    // Relaxation lengths (m)
    double relaxationY = 0.0;
    double relaxationX = 0.0;
    double halfLength = 0.0;
    double halfWidth = 0.0;
};
/// Of a tyre turned on the spot (Nm/rad)
double twistStiffness(const TwistingPatch& patch);

/// The twist (rad, positive with the wheel to the left of its rubber) after the wheel has turned by `turn`
/// and rolled `distance`, which lets it out. Beyond `most` the rubber slides.
double stepTwist(double twist, double turn, double distance, double halfLength, double most);

struct KingpinLoads {
    // Directions, one long. The body's:
    Vector3 left;
    Vector3 up;
    Vector3 forward;
    /// Out of the road
    Vector3 normal;
    Vector3 wheelForward;
    Vector3 wheelLeft;

    bool leftWheel = true;
    /// rad, positive to the left
    double steer = 0.0;
    /// Of the loaded tyre (m)
    double radius = 0.0;
    // As in `WheelStance`
    double inclination = 0.0;
    double caster = 0.0;
    double trail = 0.0;
    double scrub = 0.0;
    // The road's on the tyre: along `wheelForward`, `wheelLeft` and `normal` (N)
    double along = 0.0;
    double sideways = 0.0;
    double load = 0.0;
    /// About `normal` (Nm)
    double aligning = 0.0;
    /// About `wheelForward` (Nm)
    double tipping = 0.0;
};
/// About the kingpin, positive to the left (Nm)
double kingpinMoment(const KingpinLoads& loads);

struct PowerSteering {
    /// Between the steering wheel and the road wheels
    double ratio = 1.0;
    /// The driver's torque below which it doesn't help (Nm)
    double deadband = 0.0;
    /// And how much more until it helps fully
    double ramp = 0.0;
    /// Full help, for each Nm of the driver's
    double most = 0.0;
    /// Speeds between which the help fades away (m/s)
    std::optional<std::array<double, 2>> fade = std::nullopt;
};
/// The driver's part of `torque`, which is the kingpins' together (Nm)
double driversTorque(double torque, double speed, const PowerSteering& steering);

} // namespace lcd
