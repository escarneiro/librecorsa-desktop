#pragma once

#include "core/vector3.hpp"

#include <optional>

/// How the car stands over the road, as the air under it feels it, and the push of air from the side (the
/// web's `aero-road-frame.ts`)
namespace lcd {

/// The ground under one wheel
struct WheelGround {
    /// False in the air
    bool grounded = false;
    /// Out of the ground, one long
    Vector3 normal{0.0, 1.0, 0.0};
    /// The wheel's fixed point on the body
    Vector3 mount;
    /// Of the ground (m)
    double height = 0.0;
};

struct AxleClearance {
    /// m
    double size = 0.0;
    /// The road's there, one long
    Vector3 normal{0.0, 1.0, 0.0};
};
/// How far `point`, on the floor at an axle, is from the road, square to it
AxleClearance axleClearance(const Vector3& point, const WheelGround& left, const WheelGround& right);

/// The body's roll against the road (rad). `bodyLeft` points to the body's left, and the normals are the
/// road's at each axle.
double roadRoll(const Vector3& bodyLeft, const Vector3& front, const Vector3& rear);

/// The downforce that a body's roll leaves, as the air gets in under the floor
double rollDownforce(double roll);

/// Turns a height between a wheel and its fixed point on the body into a length along the body's `up`
double strutScale(const WheelGround& ground, const Vector3& bodyUp);

/// What a car's data tells about air from the side
struct SideAirData {
    /// m
    double wheelbase = 0.0;
    bool rearWing = false;
    bool floor = false;
    /// Drag coefficient times area (m²) of the car's map of drag for ride heights, when it has one
    std::optional<double> mapDrag = std::nullopt;
    /// And of the body
    double bodyDrag = 0.0;
    // As `SideAir`'s, when the data has them
    std::optional<double> area = std::nullopt;
    std::optional<double> forwards = std::nullopt;
    /// The height at which drag acts, over the centre of mass (m)
    std::optional<double> dragHeight = std::nullopt;
};
struct SideAir {
    /// Coefficient times area, for each radian of slip (m²)
    double area = 0.0;
    // Where it pushes, from the centre of mass (m)
    double forwards = 0.0;
    double up = 0.0;
};
SideAir sideAir(const SideAirData& data);

/// The car's movement through the air
struct AirFlow {
    /// The car's speed less the wind's (m/s)
    Vector3 speed;
    /// rad/s
    Vector3 turning;
    // The body's directions, one long
    Vector3 left;
    Vector3 up;
    Vector3 forward;
    /// kg/m³
    double density = 0.0;
};
/// The push towards the body's left (N), at `SideAir`'s place
double sidePush(const SideAir& side, const AirFlow& flow);

/// The share of a wing's force still to come that arrives within `step` seconds
double airLagShare(double step, double wheelbase, double speed);
/// Part of a wing's force comes at once and the rest with a lag: `lagged` is what `airLagShare` follows
double wingResponse(double wanted, double lagged);

} // namespace lcd
