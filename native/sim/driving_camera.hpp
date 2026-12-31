#pragma once

#include "sim/camera_feel.hpp"
#include "sim/camera_shake.hpp"
#include "sim/chase_camera.hpp"
#include "sim/driver_head.hpp"
#include "sim/driving_view.hpp"
#include "sim/helicopter_camera.hpp"
#include "sim/trackside_cameras.hpp"

namespace lcd {

/// The camera of every view but the two that the player moves (round the car, and the free one), as the web's
/// CameraRig (render/camera-rig.ts) places it
class DrivingCamera {
public:
    struct Road {
        /// DriveState::travels
        std::array<double, kWheels> travels{};
        KerbSides kerbs;
        double kmh = 0.0;
        /// The car's place on the lap, where it is drawn
        double s = 0.0;
    };
    /// The driver's, in the views from it
    struct Head {
        /// On its own neck; otherwise it is fixed to the car
        bool free = false;
        /// The car is driven, not paused or played back; and what that does to the head
        bool driving = false;
        HeadLoad load;
        /// The helmet camera's strength, if the player wants it; only on a free head
        std::optional<double> helmet = std::nullopt;
        bool openCockpit = false;
        /// Where the player looks, in the views from inside
        LookAngles look{};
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
                const CarShape& shape, const Road& road, const CameraFeelNow& feel, const Head& head);
    /// Starts over from the car's pose, as when it has been put somewhere else
    void reset();
    /// The circuit's cameras; without any that view is the usual one behind the car
    void setStations(TracksideStations stations);

private:
    ChaseCamera chase_;
    HelicopterCamera helicopter_;
    std::optional<TracksideCameras> trackside_;
    RoadShake roadShake_;
    Neck neck_;
    HelmetCamera helmet_;
    LookingHead looking_;
    /// Driven so far (s)
    double time_ = 0.0;
};

} // namespace lcd
