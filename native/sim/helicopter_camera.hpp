#pragma once

#include "sim/car_pose.hpp"

namespace lcd {

/// High over the car, from behind, gliding after it: the web's `helicopter` view (render/camera-rig.ts)
class HelicopterCamera {
public:
    static constexpr double kFieldOfViewDeg = 52.0;

    struct View {
        Vector3 position;
        Vector3 lookAt;
    };

    /// @param seconds since the last update
    View update(double seconds, const CarPose& car);
    /// Straight over the car at the next update. It notices large jumps itself.
    void reset() { started_ = false; }

private:
    bool started_ = false;
    Vector3 car_;
    View now_;
    /// Where it would have been without its lag, at the last update
    View wanted_;
};

} // namespace lcd
