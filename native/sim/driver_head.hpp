#pragma once

#include "sim/camera_shake.hpp"
#include "sim/car_pose.hpp"

#include <array>
#include <cstdint>

namespace lcd {

/// What moves a driver's head, besides what CarPose says
struct HeadLoad {
    // Of the car (m/s), forwards and to the left
    double forwards = 0.0;
    double sideways = 0.0;
    /// The middle of the road a little further on (`Neck::kLooksAhead`)
    Vector3 ahead;
    /// How far the car is from the middle of the road, either way (m)
    double offMiddle = 0.0;
    /// What the driver weighs, along the car's own up (DriveState::chassisG)
    double upG = 1.0;
    double kmh = 0.0;
};

/// How a head is moved from where the car holds it, in the car's axes
struct HeadPose {
    // Metres
    double right = 0.0;
    double up = 0.0;
    double forwards = 0.0;
    // Radians
    /// + looks up
    double pitch = 0.0;
    /// + looks left
    double yaw = 0.0;
    /// + its top leans to the right
    double roll = 0.0;
};

/// A camera at the head moved so
CameraPlace withHead(const CameraPlace& from, const HeadPose& head, const CarPose& car);

/// Where the player turns the driver's head (radians), in the car: yaw + to the left, pitch + up
struct LookAngles {
    double yaw = 0.0;
    double pitch = 0.0;
};

/// The head as the player looks around (the web's `FreeLookHead`): it follows softly, and no faster than a
/// head turns
class LookingHead {
public:
    LookAngles update(double seconds, const LookAngles& target);
    void reset();

private:
    struct Axis {
        double at = 0.0;
        double speed = 0.0;
        void follow(double target, double seconds);
    };
    Axis yaw_;
    Axis pitch_;
};

/// A camera at the head turned so: about the car's up, then about its own sideways, which keeps the picture
/// level
CameraPlace lookingAround(const CameraPlace& from, const LookAngles& look, const CarPose& car);

/// The driver's neck (the web's render/camera-rig.ts, head movement "natural"): it holds the eyes steady
/// against the body's quick pitch and roll, and turns them a little to where the car slides and to the corner
/// ahead
class Neck {
public:
    /// How far on the driver looks (m)
    static constexpr double kLooksAhead = 25.0;

    /// Asked for each frame, whatever the view
    /// @param load none while the head is held to the car: it goes back there
    HeadPose update(double seconds, const CarPose& car, const HeadLoad* load);

private:
    HeadPose now_;
    /// 1 on the road ahead, falling to 0 in a long slide
    double followsRoad_ = 1.0;
    /// The driver's own idea of up, which is late
    Vector3 up_{0.0, 1.0, 0.0};
};

/// The helmet camera (the web's render/head-motion.ts): the head as a weight on a springy neck, thrown about
/// by braking, corners and bumps, and in an open car buffeted by the air
class HelmetCamera {
public:
    HelmetCamera();

    /// @param strength 1 for the usual
    HeadPose update(double seconds, const CarPose& car, const HeadLoad& load, double strength,
                    bool openCockpit);
    /// The head at rest again, as when the camera is turned off
    void reset();

private:
    struct Spring {
        double at = 0.0;
        double speed = 0.0;

        void step(double seconds, double target, double turnRate, double damping);
    };

    /// -1 to 1, the same each time the program runs
    double noise();
    void buffet(double seconds, double kmh, double strength, HeadPose& pose);

    static constexpr std::size_t kAxes = 4;
    static constexpr std::size_t kWaves = 3;

    Spring along_;
    Spring across_;
    Spring bump_;
    // The forces, smoothed a little
    double alongG_ = 0.0;
    double acrossG_ = 0.0;
    /// The bumps alone, without what lasts
    double bumpG_ = 0.0;
    double lastUpG_ = 1.0;
    bool started_ = false;
    std::array<std::array<double, kWaves>, kAxes> phases_{};
    std::array<double, kAxes> loudness_{};
    /// A usual frame's time (s)
    double frame_ = 1.0 / 60.0;
    std::uint32_t seed_ = 0x6d2b79f5;
};

} // namespace lcd
