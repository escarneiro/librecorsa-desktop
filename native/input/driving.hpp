#pragma once

#include "input/button_actions.hpp"
#include "input/wheel.hpp"
#include "sim/drive_state.hpp"
#include "sim/driven_car.hpp"
#include "sim/steering_assist.hpp"

#include <limits>
#include <optional>

/// The player's keys, gamepad and wheel, frame by frame, as the car's input (the web's `drive-session.ts`,
/// `stick-shape.ts`, `keyboard-pedals.ts` and `device-input.ts`). No SDL or Qt here: the app reads the devices
/// and hands over what they say.
namespace lcd {

/// A stick's travel (-1 to 1) through its dead zones and curve: 0 inside `deadzone`, full a little before the
/// stop by `outer`, finer near the centre with `linearity` above 1
double shapeStick(double x, double deadzone, double outer, double linearity);

/// A pedal worked by a key, one frame towards `target`: a full travel takes `rise` seconds down and `fall` up
double rampKeyPedal(double value, double target, double seconds, double rise, double fall);

// A key's pedal goes all the way back up in this long (s)
inline constexpr double kKeyThrottleFall = 0.1;
inline constexpr double kKeyBrakeFall = 0.08;

/// Eases a key's pedal back while the tyres pass their grip and lets it come back as they recover: a stand-in,
/// with the car's own ABS or traction control off, for the feel of a pedal. Adapted in the web version from
/// AC-Advanced-Gamepad-Assist 1.5.5 by Adam D. (MIT, see CREDITS.md).
class KeyPedalHelp {
public:
    /// The share left of the brake key's pedal
    /// @param slip all four tyres', 1 at their peak
    /// @param active false with the car's ABS on, which resets it
    /// @param strength 0 to 1: stronger backs off earlier and further
    double brake(bool held, double pedal, double slip, double seconds, bool active, double strength = 0.5);
    /// The share left of the throttle key's pedal
    /// @param slip the rear tyres'
    double throttle(bool held, double pedal, double slip, double speed, double seconds, bool active,
                    double strength = 0.5);
    void reset();

private:
    struct Pedal {
        double scale = 1.0;
        double before = std::numeric_limits<double>::quiet_NaN();
        double update(bool held, double pedal, double slip, double least, double seconds);
        void reset();
    };
    Pedal brake_;
    Pedal throttle_;
};

/// The keys held now
struct HeldKeys {
    bool throttle = false;
    bool brake = false;
    bool left = false;
    bool right = false;
    /// A fixed part of the pedal
    bool halfThrottle = false;
    bool halfBrake = false;
    /// Pulled all the way at once, like a lever
    bool handbrake = false;
    bool clutch = false;
    /// Changes no gear while held, but says that the keyboard drives
    bool gearUp = false;
    /// All that the battery gives
    bool boost = false;
};

/// Keys pressed since the last frame
struct KeyPresses {
    bool shiftUp = false;
    bool shiftDown = false;
    bool neutral = false;
    bool flaps = false;
    bool overtake = false;
};

/// As the web version's defaults
struct PadTuning {
    /// The stick's smoothing in the steering assist
    double steeringRate = 0.5;
    double deadzone = 0.05;
    double outerDeadzone = 0.02;
    double linearity = 1.0;
    // Pedal curves: above 1 lighter at first
    double throttleGamma = 1.0;
    double brakeGamma = 1.8;
    /// Where each pedal is; without a clutch the car works its own
    PedalSources pedals = defaultPedals();
    /// The right stick steers, not the left
    bool steersRight = false;
    /// Of a stick with pedals
    double pedalDeadzone = 0.1;
    AssistTuning assist;
};

struct KeyTuning {
    // Seconds for a full pedal
    double throttleRise = 0.25;
    double brakeRise = 0.17;
    // Seconds of the steering ramp, out and back
    double steerRise = kKeySteerRise;
    double steerReturn = kKeySteerReturn;
    /// How quickly a held key steers in, 0.5 to 1.5
    double steerSensitivity = 1.0;
    double halfThrottle = 0.5;
    double halfBrake = 0.5;
    // The pedal help, for cars with their traction control or ABS off
    bool exitHelp = true;
    bool brakeHelp = true;
    double helpStrength = 0.5;
    /// There is a key for the clutch
    bool hasClutch = false;
    AssistTuning assist;
};

/// The steering assist's settings for these
SteeringAssistSettings assistSettings(const PadTuning& pad, const KeyTuning& keys);

/// What the buttons do this frame, and a handbrake lever, pulled from 0 to 1
struct ButtonInput {
    ButtonActions::Frame actions;
    double lever = 0.0;
};

/// A gamepad's pedal, 0 to 1, before its curve
/// @param deadzone of a stick
double padPedal(const PadReading& pad, const std::optional<PedalSource>& source, double deadzone);

/// Turns the keys and a gamepad or a wheel into the car's input, once a frame. The keys drive with either:
/// the pedal pressed furthest wins, and the steering assist chooses between the keys and the stick or rim. A
/// wheel, when there is one, is the device, and the gamepad is left alone.
class DrivingControls {
public:
    PadTuning pad;
    KeyTuning keys;
    /// The wheel's settings are its `tuning`
    WheelControls wheel;
    /// The car's steering wheel lock to lock (degrees): the rim turns as far
    double wheelLock = kCarWheelLock;

    struct Frame {
        PlayerInput input;
        /// The player has taken the controls: the autopilot should let go
        bool takesOver = false;
        /// The wheel's rim (degrees, + to the right), for its force. Nothing without a wheel.
        std::optional<double> rim;
    };

    /// @param gamepad, steeringWheel nothing without one
    /// @param car as of now, for the pedal help
    Frame frame(const HeldKeys& held, const KeyPresses& pressed, const ButtonInput& buttons,
                const std::optional<PadReading>& gamepad, const std::optional<WheelReading>& steeringWheel,
                const DriveState& car, double seconds);

    /// No buttons
    Frame frame(const HeldKeys& held, const KeyPresses& pressed, const std::optional<PadReading>& gamepad,
                const std::optional<WheelReading>& steeringWheel, const DriveState& car, double seconds) {
        return frame(held, pressed, {}, gamepad, steeringWheel, car, seconds);
    }

    /// Nor a wheel
    Frame frame(const HeldKeys& held, const KeyPresses& pressed, const std::optional<PadReading>& gamepad,
                const DriveState& car, double seconds) {
        return frame(held, pressed, {}, gamepad, std::nullopt, car, seconds);
    }

    enum class Device { None, Keys, Pad, Wheel };
    Device drivenWith() const { return drivenWith_; }
    /// The player drove with a gamepad or a wheel last, not with keys
    bool onPedals() const { return drivenWith_ == Device::Pad || drivenWith_ == Device::Wheel; }
    /// Pedals up and the rim's filter at the centre, as after a pause
    void reset();

private:
    double keyThrottle_ = 0.0;
    double keyBrake_ = 0.0;
    KeyPedalHelp help_;
    HeldKeys heldBefore_;
    double keyClutch_ = 0.0;
    /// A clutch on one of the pad's buttons
    double buttonClutch_ = 0.0;
    /// What the player drove with last: its clutch counts
    Device drivenWith_ = Device::None;
};

} // namespace lcd
