#pragma once

#include "core/vector3.hpp"

#include <array>
#include <optional>
#include <string_view>

namespace lcd {

/// Where a driven car is watched from: the web's `CameraMode`s (render/camera-modes.ts) that the port has,
/// its own view over the hood, and the one that the player turns round the car. The camera key goes through
/// the first nine.
enum class DrivingView {
    Cockpit,
    Dash,
    Pod,
    Hood,
    Bumper,
    ChaseClose,
    Chase,
    ChaseFar,
    Around,
    Shoulder,
    ChaseLow,
    Helicopter
};
inline constexpr std::size_t kDrivingViews = 12;

struct ViewTraits {
    /// In the settings' `camera`
    std::string_view name;
    /// Fixed to the car, and heard as from inside it
    bool onCar = false;
    /// At the driver's head, which holds it still
    bool atHead = false;
    /// In the cabin, whose dark trim fills much of the picture
    bool inCabin = false;
    /// The player's field of view is for this one
    bool usualFieldOfView = false;
    /// From behind the car
    bool chases = false;
};

/// A place on a car's body to watch from, looking forwards
struct CarEye {
    /// In the model
    Vector3 position;
    /// + looks up
    double pitch;
    double fieldOfViewDeg;
};

const ViewTraits& traitsOf(DrivingView view);
std::optional<DrivingView> drivingViewNamed(std::string_view name);

/// The one that the camera key goes to; from a view outside its round, the first
DrivingView viewAfter(DrivingView view);

/// How much brighter than outside the picture is in a view of a car: an eye gets used to a closed cabin's
/// shade
double cabinExposure(DrivingView view, bool closedCabin);

} // namespace lcd
