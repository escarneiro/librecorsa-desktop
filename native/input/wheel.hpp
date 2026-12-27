#pragma once

#include <cstdint>
#include <optional>

/// A steering wheel and its pedals, as the web version's `device-input.ts` reads them: the rim's angle onto the
/// car's own lock, the pedals through their calibration and the brake's curve, and the rim's filter. No SDL here.
namespace lcd {

/// Lock to lock (degrees) of a car the web version has no figure for: a formula car's
inline constexpr double kCarWheelLock = 360.0;
/// The player's own lock for a car is never slower than this (degrees)
inline constexpr double kLeastOwnWheelLock = 180.0;

/// How far the car's steering wheel turns lock to lock (degrees): the player's own when it is quicker than the
/// car's real one and no slower than kLeastOwnWheelLock, else the real one (or kCarWheelLock without one)
double carWheelLock(double real, std::optional<double> own = std::nullopt);

/// Where an axis rests with the rim straight, and whether turning left raises it
struct SteeringAxis {
    double center = 0.0;
    bool invert = false;
};

/// The rim's angle (-1 to 1, right positive) as the car's rack: the rim's turn maps 1:1 onto the car's
/// steering wheel, and a base set narrower than the car's lock reaches full lock at its own end
/// @param raw the axis, -1 to 1 over the base's whole `rotation` (degrees)
/// @param deadzone a share of half the rotation, around the centre
double wheelSteerValue(double raw, const SteeringAxis& axis, double rotation, double deadzone = 0.0,
                       double carLock = kCarWheelLock);

/// The rim's angle from the centre (degrees, right positive), before the car's lock limits it
double wheelRimAngle(double raw, const SteeringAxis& axis, double rotation);

/// An axis' values with the pedal released and fully down
struct PedalAxis {
    double idle = 1.0;
    double full = -1.0;
};

/// A pedal, 0 released to 1, with a little slack at the top for a resting pedal's noise
/// @param gamma the pedal's curve: above 1 finer at first
double pedalValue(double raw, const PedalAxis& axis, double gamma = 1.0);

/// A wheel's settings, as the web version's defaults for a belt or gear driven base like the G29
struct WheelTuning {
    /// The rotation the base's driver is set to, lock to lock (degrees)
    double rotation = 900.0;
    /// A share of half the rotation
    double deadzone = 0.01;
    /// The rim's filter (s); 0 none
    double smoothing = 0.025;
    double brakeGamma = 2.4;
};

/// A wheel and its pedals as they are now, as raw axes
struct WheelReading {
    /// `InputDevice::id`, for its force
    std::uint32_t device = 0;
    double steer = 0.0;
    double throttle = 1.0;
    double brake = 1.0;
    /// Nothing where the pedals have none
    std::optional<double> clutch;
    /// What the axes' values mean
    SteeringAxis steerAxis;
    PedalAxis throttleAxis;
    PedalAxis brakeAxis;
    PedalAxis clutchAxis;
    /// The rim has really said where it is, rather than being taken as straight for want of news
    bool steerHeard = true;
    /// The player calibrated the clutch: it is theirs from the start
    bool ownClutch = false;
    /// What the base's driver says it is set to (degrees), where it says
    std::optional<double> rotation;
};

/// The wheel's part of a frame
struct WheelFrame {
    /// The rack, -1 to 1
    double steer = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    double clutch = 0.0;
    /// The clutch pedal is the player's: calibrated by them, or pressed past half its travel once, after it
    /// was seen released
    bool clutchBound = false;
    /// The rim's angle as read, before the filter and the car's lock (degrees, + to the right): for its force
    double rim = 0.0;
};

/// Reads a wheel frame by frame: the rim through its filter, the pedals through their calibration
class WheelControls {
public:
    WheelTuning tuning;

    /// @param carLock lock to lock of the car's steering wheel (degrees)
    WheelFrame frame(const WheelReading& wheel, double carLock, double seconds);

    /// The rim's filter back to the centre. A clutch the player has used stays theirs.
    void reset();

private:
    double smoothed_ = 0.0;
    /// Seen released, then pressed: nothing yet, seen released, or seen pressed at first and so never bound
    enum class ClutchSeen { Not, Released, PressedFirst };
    ClutchSeen clutchSeen_ = ClutchSeen::Not;
    bool clutchBound_ = false;
};

} // namespace lcd
