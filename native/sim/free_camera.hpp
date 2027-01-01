#pragma once

#include "sim/car_pose.hpp"

#include <optional>

namespace lcd {

/// A camera that the player flies about the circuit: the web's `free` view (render/free-camera.ts)
class FreeCamera {
public:
    /// How it is flown just now, each from -1 to 1
    struct Stick {
        /// The way it looks
        double forwards = 0.0;
        double right = 0.0;
        /// Straight up, whichever way it looks
        double up = 0.0;
        bool fast = false;
        bool slow = false;
        /// Turning to the left, and up (rad/s)
        double yaw = 0.0;
        double pitch = 0.0;
    };
    struct View {
        Vector3 position;
        Quaternion turn;
        double fieldOfViewDeg;
    };

    /// Beside the car at the next update, a little behind and over it. The speed stays as chosen.
    void reset();
    /// Whether it has a place yet
    bool started() const { return started_; }
    const Vector3& position() const { return position_; }

    /// @param lowest it stays over this height, where there is ground
    View update(double seconds, const CarPose& car, const Stick& stick, std::optional<double> lowest);
    /// To the left, and up (rad)
    void look(double yaw, double pitch);
    void changeSpeed(double times);
    void changeFieldOfView(double degrees);

    double speed() const { return speed_; }

private:
    void startBeside(const CarPose& car);

    bool started_ = false;
    Vector3 position_;
    Vector3 velocity_;
    double yaw_ = 0.0;
    double pitch_ = 0.0;
    /// Metres per second
    double speed_ = 18.0;
    double fieldOfViewDeg_ = 55.0;
};

} // namespace lcd
