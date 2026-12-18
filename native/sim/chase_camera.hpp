#pragma once

#include "sim/car_pose.hpp"

namespace lcd {

/// A camera that trails the car's way rather than its nose, so that the car is seen to turn. It falls back
/// when the car speeds up, closes in under braking, sways out in corners and leans a little with them. The
/// web version's `chase` view (src/lib/render/chase-camera.ts), without what the 2026 cars' boost and the
/// kerbs add.
class ChaseCamera {
public:
    struct View {
        Vector3 position;
        Vector3 lookAt;
        Vector3 up;
        /// From the picture's bottom to its top
        double fieldOfViewDeg;
    };

    /// @param seconds since the last update
    View update(double seconds, const CarPose& car, const CarShape& shape);
    /// Starts over from the car's pose, as when it has been put somewhere else. It notices large jumps
    /// itself.
    void reset() { started_ = false; }

private:
    void start(const CarPose& car, const Vector3& forward, const Vector3& levelForward);

    bool started_ = false;
    Vector3 lastPosition_;
    Vector3 velocity_;
    double speed_ = 0.0;
    /// Where it looks, seen from above
    Vector3 direction_;
    double pitch_ = 0.0;
    double roll_ = 0.0;
    double fieldOfViewDeg_ = 0.0;
    /// The car's G-forces (to the right, up, forward), smoothed a lot and a little
    Vector3 load_;
    Vector3 shake_;
    double lastLift_ = 0.0;
    /// The vertical G without what is steady, such as downforce
    double lift_ = 0.0;
};

} // namespace lcd
