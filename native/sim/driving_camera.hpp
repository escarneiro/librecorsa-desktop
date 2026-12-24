#pragma once

#include "sim/camera_feel.hpp"
#include "sim/camera_shake.hpp"
#include "sim/chase_camera.hpp"
#include "sim/driving_view.hpp"
#include "sim/helicopter_camera.hpp"

namespace lcd {

/// The camera of every view but the one round the car, as the web's CameraRig (render/camera-rig.ts) places
/// it with the driver's head held still
class DrivingCamera {
public:
    struct Road {
        /// DriveState::travels
        std::array<double, kWheels> travels{};
        KerbSides kerbs;
        double kmh = 0.0;
    };
    struct View {
        CameraPlace place;
        double fieldOfViewDeg;
    };

    /// Asked for each frame, whatever the view, as the shake goes on from one to the next
    /// @param seconds since the last update, 0 in a pause
    /// @param eye the place on the car, in its axes from the middle between the axles; none for a view from
    /// outside
    View update(double seconds, DrivingView view, const CarEye* eye, const CarPose& car,
                const CarShape& shape, const Road& road, const CameraFeelNow& feel);
    /// Starts over from the car's pose, as when it has been put somewhere else
    void reset();

private:
    ChaseCamera chase_;
    HelicopterCamera helicopter_;
    RoadShake roadShake_;
    /// Driven so far (s)
    double time_ = 0.0;
};

} // namespace lcd
