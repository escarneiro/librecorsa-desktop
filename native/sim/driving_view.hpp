#pragma once

#include "core/vector3.hpp"

#include <array>
#include <optional>
#include <string_view>

namespace lcd {

/// Where a driven car is watched from: the web's `CameraMode`s (render/camera-modes.ts) that the port has,
/// its own view over the hood, and the one that the player turns round the car. The camera key goes through
/// the first nine; the last two have keys of their own.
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
    Helicopter,
    /// The cameras beside the track (sim/trackside_cameras)
    Trackside,
    /// Flown by the player (sim/free_camera): never kept
    Free
};
inline constexpr std::size_t kDrivingViews = 14;

/// When a view has the HUD's mirror, if the player leaves it to the game (hud/hud_mirror)
enum class HudMirror {
    /// With others about: the car's own mirrors aren't in the picture
    Alone,
    /// The same, for a car whose own don't show its sides
    WithoutCars,
    /// In races
    InRaces,
    /// Not even if the player always wants it: too far from the car
    Never
};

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
    /// The driver's mirrors are in front of it
    bool facesMirrors = false;
    /// It may have a converted car's mirrors in the picture
    bool seesMirrors = false;
    HudMirror hudMirror = HudMirror::Never;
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
