#pragma once

#include "v4/body_outline.hpp"
#include "v4/car_state.hpp"

#include <array>
#include <utility>

// Contact between two cars (lc-ai's `obb.rs`): the oriented boxes' impulse of `resolveCarToCarObbCollision`,
// the field's caps on what it hands a car, and a world point in a car's frame. Three.js's axes: y up, a car's
// forward its +z, its left +x
namespace lcd::v4 {

inline constexpr double kObbMaxSeparationM = 0.25;
inline constexpr double kObbRestitution = 0.22;
inline constexpr double kObbFriction = 0.28;
inline constexpr double kContactMaxPosM = 0.25;
inline constexpr double kContactMaxDvMs = 6.0;
inline constexpr double kContactMaxDyawRads = 0.25;
/// On V4, the most a hit between two cars may change a car's yaw rate in one step (rad/s)
inline constexpr double kV4ContactMaxDyawRads = 10.0;

/// A car's box in the world with its motion
struct RigidBodyCollisionCar {
    double x = 0.0, y = 0.0, z = 0.0;
    double fwdX = 0.0, fwdZ = 0.0;
    double vx = 0.0, vz = 0.0;
    /// + counter-clockwise from above
    double yawRateRadS = 0.0;
    double massKg = 0.0;
    double yawInertiaKgM2 = 0.0;
    double halfLengthM = 0.0;
    double halfWidthM = 0.0;
    double centreAheadM = 0.0;
};

struct ObbCollisionResolution {
    bool collided = false;
    double penetrationM = 0.0;
    double nx = 0.0, nz = 0.0;
    double impactSpeedMs = 0.0;
    double contactX = 0.0, contactZ = 0.0;
    std::array<double, 2> posDeltaA{}, posDeltaB{}, velDeltaA{}, velDeltaB{};
    double yawDeltaA = 0.0, yawDeltaB = 0.0;
};

ObbCollisionResolution resolveCarToCarObbCollision(const RigidBodyCollisionCar& a,
                                                   const RigidBodyCollisionCar& b, double restitution,
                                                   double friction);
/// `fieldContactYawCap`
double fieldContactYawCap(double impactMs);
/// `fieldContactDvCap`
double fieldContactDvCap(double impactMs);

/// The rigid body `fillObb` reads off a car
struct ObbCarState {
    /// The model origin: the centre of gravity less its height along the body's up axis
    double worldX = 0.0, worldY = 0.0, worldZ = 0.0;
    double qx = 0.0, qy = 0.0, qz = 0.0, qw = 1.0;
    /// Body velocity: forward, + left
    double vxMs = 0.0, vyMs = 0.0;
    /// + turning right
    double yawRateRadS = 0.0;
    double massKg = 0.0;
    double yawInertiaKgM2 = 0.0;

    static ObbCarState of(const VehiclePhysics& v);
};

void fillObb(const ObbCarState& s, const ContactBox& b, RigidBodyCollisionCar& out);

struct ObbDeltas {
    double dx = 0.0, dz = 0.0, dvx = 0.0, dvz = 0.0, dyaw = 0.0;
};
ObbDeltas clampObbDeltas(std::array<double, 2> pos, std::array<double, 2> vel, double yaw, double maxDv,
                         double maxYaw);
/// The capped deltas onto the car; what was applied
ObbDeltas applyObbDeltas(VehiclePhysics& v, std::array<double, 2> pos, std::array<double, 2> vel, double yaw,
                         double maxDv, double maxYaw);
/// A world point in the frame of a car at (cx, cz) heading (fwdX, fwdZ): (+ left, + forward)
std::pair<double, double> worldToCarLocal(double px, double pz, double cx, double cz, double fwdX,
                                          double fwdZ);

} // namespace lcd::v4
