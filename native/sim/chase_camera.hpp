#pragma once

#include "sim/car_pose.hpp"

namespace lcd {

/// Where a camera trails the car
struct ChasePlace {
    /// Metres behind the rear axle, and over the centre of gravity
    double distance;
    double height;
    double pitchDeg;
    double fieldOfViewDeg;
    /// Added at 350 km/h
    double widerDeg;
    /// More height for a car taller than a formula car, for each metre of it
    double tallCarScale = 0.0;
};
inline constexpr ChasePlace kChaseClose{1.95, 0.98, -3.5, 62.0, 7.5};
inline constexpr ChasePlace kChaseUsual{3.0, 1.24, -4.0, 60.0, 8.0};
inline constexpr ChasePlace kChaseFar{4.9, 1.88, -6.5, 58.0, 8.0};
inline constexpr ChasePlace kChaseLow{2.55, 0.68, -1.8, 64.0, 7.0, 1.8};

/// A camera that trails the car's way rather than its nose, so that the car is seen to turn. It falls back
/// when the car speeds up, closes in under braking, sways out in corners and leans a little with them. The
/// web version's chase views (src/lib/render/chase-camera.ts), without its bobbing on kerbs: 18 mm at 15 Hz
/// whatever the speed, so a car standing on one shook without end.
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
    /// @param place it glides from one to another
    View update(double seconds, const CarPose& car, const CarShape& shape,
                const ChasePlace& place = kChaseUsual);
    /// Starts over from the car's pose, as when it has been put somewhere else. It notices large jumps
    /// itself.
    void reset() { started_ = false; }

private:
    void start(const CarPose& car, const Vector3& forward, const Vector3& levelForward,
               const ChasePlace& place, double height);

    bool started_ = false;
    Vector3 lastPosition_;
    Vector3 velocity_;
    double speed_ = 0.0;
    /// Where it looks, seen from above
    Vector3 direction_;
    double pitch_ = 0.0;
    double roll_ = 0.0;
    double fieldOfViewDeg_ = 0.0;
    // As far as it has glided to its place
    double distance_ = 0.0;
    double height_ = 0.0;
    double lookDown_ = 0.0;
    /// It falls back a little while a single-seater has its boost
    double boostBack_ = 0.0;
    /// The car's G-forces (to the right, up, forward), smoothed a lot and a little
    Vector3 load_;
    Vector3 shake_;
    double lastLift_ = 0.0;
    /// The vertical G without what is steady, such as downforce
    double lift_ = 0.0;
};

/// Whether the car is further from where a camera last saw it than it could have driven
bool jumped(const Vector3& last, const CarPose& car, double seconds);

} // namespace lcd
