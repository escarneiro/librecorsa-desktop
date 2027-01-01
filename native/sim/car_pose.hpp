#pragma once

#include "core/quaternion.hpp"

#include <array>
#include <optional>

namespace lcd {

/// In the order of CarPose::wheels
enum Wheel { kLeftFront, kRightFront, kLeftRear, kRightRear, kWheels };

/// How a driven car's tyre stands, to draw it. Places are in the car's own axes, from CarPose::position
struct TyreStand {
    Vector3 hub;
    /// How fast the hub rises from the car (m/s)
    double hubSpeed = 0.0;
    /// The bottom of the tyre, straight under the hub
    Vector3 foot;
    /// Unloaded (m)
    double radius = 0.0;
    /// How far the road presses it in (m), and whether it does
    double pressed = 0.0;
    bool onRoad = false;
    // How far the tread is pulled against the rim (m): + backwards from where the wheel drives to, and + to
    // the left of where it slides
    double pulledAlong = 0.0;
    double pulledSideways = 0.0;
    /// rad/s, + forward
    double spinSpeed = 0.0;
};

struct WheelPose {
    /// The hub's height in the world
    double hubHeight = 0.0;
    /// + turns it to the left
    double steer = 0.0;
    /// How far it has rolled (rad), + forward
    double spin = 0.0;
    /// The height of the road under it in the world, on a car that is driven here
    std::optional<double> road = std::nullopt;
    /// Of the same car
    std::optional<TyreStand> stand = std::nullopt;
};

/// Where a car and its parts are at one moment, and what the cameras that follow it need. Metres, seconds and
/// radians; a car's own axes are x to its left, y up and z forward.
struct CarPose {
    /// On the ground under the centre of gravity
    Vector3 position;
    Quaternion orientation;
    Vector3 velocity;
    std::array<WheelPose, kWheels> wheels;
    /// Share of the steering's lock, + to the right
    double steering = 0.0;
    /// + speeding up
    double longitudinalG = 0.0;
    /// + turning right
    double lateralG = 0.0;
    /// 1 at rest on flat ground
    double verticalG = 1.0;
    /// How far the flaps of its front wing and of its rear one are open, from 0 to 1
    std::array<double, 2> flaps{};
    /// A single-seater's extra power is on, by the driver's button
    bool boosts = false;
};

/// What stays the same of a car
struct CarShape {
    double wheelbase = 0.0;
    /// The centre of gravity over the ground, at rest
    double gravityHeight = 0.0;
    /// The point halfway between the axles, ahead of the centre of gravity
    double middle = 0.0;
};

} // namespace lcd
