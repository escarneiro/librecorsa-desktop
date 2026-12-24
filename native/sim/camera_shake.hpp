#pragma once

#include "sim/car_pose.hpp"

#include <array>
#include <cstdint>

namespace lcd {

/// How a camera is shaken: turned (rad) and lifted (m)
struct Shake {
    /// + looks up
    double pitch = 0.0;
    /// + leans to the left
    double roll = 0.0;
    double heave = 0.0;

    friend Shake operator+(const Shake& a, const Shake& b) {
        return {a.pitch + b.pitch, a.roll + b.roll, a.heave + b.heave};
    }
    friend Shake operator*(const Shake& a, double by) { return {a.pitch * by, a.roll * by, a.heave * by}; }
};

/// Which side's wheels are on a kerb
struct KerbSides {
    bool left = false;
    bool right = false;

    bool any() const { return left || right; }
};

/// What a view on the car feels of the road through its suspension: the web's CockpitMicroShake
/// (render/camera-rig.ts). At most 0.6 degrees and 4 mm.
class RoadShake {
public:
    /// @param travels how far each wheel is pressed up from rest (mm)
    Shake update(double seconds, const std::array<double, kWheels>& travels, const KerbSides& kerbs,
                 double kmh);
    /// Starts over, as for a car put elsewhere
    void reset();

private:
    /// A weight on a spring
    struct Spring {
        double at = 0.0;
        double speed = 0.0;

        void step(double target, double seconds);
        void keepWithin(double most);
    };

    /// -1 to 1, the same each time the program runs
    double noise();

    bool started_ = false;
    std::array<double, kWheels> travels_{};
    std::array<double, kWheels> speeds_{};
    /// The speeds without their slow changes, and how far they lead
    std::array<double, kWheels> quick_{};
    std::array<double, kWheels> moved_{};
    Spring pitch_;
    Spring roll_;
    Spring heave_;
    KerbSides kerbs_;
    std::uint32_t seed_ = 0x2545f491;
};

/// The shake that the player asks for (the web's cameraBuffet, render/camera-feel.ts): the air's, more the
/// faster the car goes, and a rattle on kerbs
/// @param time in seconds
/// @param amount 0 to 1
Shake airShake(double time, double kmh, bool onKerb, double amount);

/// What a view on the car is shaken by
/// @param road RoadShake::update
/// @param air airShake
/// @param still the view is at the driver's head: the road's shake only as far as the player asks for it
Shake onCarShake(const Shake& road, const Shake& air, bool still, double amount);

/// How far a kerb lifts a camera behind the car (m)
double kerbLift(double time);

/// Where a camera is and how it is turned; `looking` and `up` have length 1 and a right angle between them
struct CameraPlace {
    Vector3 position;
    Vector3 looking;
    Vector3 up;
};

/// Fixed to the car
/// @param at in the car's axes, from CarPose::position
/// @param pitch + looks up
CameraPlace cameraOnCar(const Vector3& at, double pitch, const CarPose& car, const Shake& shake);
/// @param up may lean forwards or back; only its direction across the way it looks counts
/// @param carUp which way the shake lifts it
CameraPlace shaken(const Vector3& position, const Vector3& lookAt, const Vector3& up, const Vector3& carUp,
                   const Shake& shake);

} // namespace lcd
