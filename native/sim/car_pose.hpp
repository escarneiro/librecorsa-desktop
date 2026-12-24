#pragma once

#include "core/quaternion.hpp"

#include <array>
#include <optional>

namespace lcd {

/// In the order of CarPose::wheels
enum Wheel { kLeftFront, kRightFront, kLeftRear, kRightRear, kWheels };

struct WheelPose {
    /// The hub's height in the world
    double hubHeight = 0.0;
    /// + turns it to the left
    double steer = 0.0;
    /// How far it has rolled (rad), + forward
    double spin = 0.0;
    /// The height of the road under it in the world, on a car that is driven here
    std::optional<double> road = std::nullopt;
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
