#pragma once

#include "core/jsmath.hpp"
#include "sim/car_data.hpp"
#include "sim/tyre_slip.hpp"

#include <limits>
#include <optional>

/// Steering with keys or a stick, as a driver with a wheel would steer (the web's `steering-assist.ts` and
/// `keyboard-steer.ts`). Adapted there from AC-Advanced-Gamepad-Assist 1.5.5 by Adam D. (MIT, see CREDITS.md).
///
/// A key is all or nothing and a stick has little travel, so they don't turn the wheels themselves. The keys
/// ramp, and both go through a smoother. Full input turns the front tyres to just under their grip, which is
/// learned as they corner. The wheels turn towards where the rear axle travels while the input is centred,
/// which straightens the car and catches slides. Steering into a slide is held to a sensible correction, and
/// the car rotating faster than its grip can turn it takes some off. A held key that the rear slides out
/// under gives way to the straightening until the rear grips again.
///
/// Steering is positive to the right here.
namespace lcd {

// The keyboard's usual ramp: seconds out of the centre, and back to it
inline constexpr double kKeySteerRise = 0.22;
inline constexpr double kKeySteerReturn = 0.14;

/// Between `slow` and `fast`, at a speed (m/s)
double keySteerRate(const KeyboardSteer& car, double speed);

/// One device's sliders, as the player sees them
struct AssistTuning {
    /// From 0 to 1
    double selfSteer = 0.5;
    double damping = 0.5;
    /// Of calmer steering at speed
    double calm = 0.5;
    /// Added to 85 % of the tyres' peak slip, from -0.25 to 0.03
    double gripMargin = 0.0;
    /// The most that the wheels turn by themselves (degrees, 5 to 30)
    double mostSelfSteer = 25.0;
};

/// Each one in its range, and the usual one where it isn't a number
AssistTuning sane(const AssistTuning& tuning);

/// One device's sliders, as the assist uses them
struct DeviceAssist {
    double selfSteerResponse = 0.0;
    double damping = 0.0;
    /// Degrees
    double mostSelfSteer = 0.0;
    double mostLimitCut = 0.0;
    double countersteerResponse = 0.0;
    /// Of the tyres' peak slip
    double targetSlip = 0.0;
    /// How the smoothing changes with speed: quicker when above 0
    double rateWithSpeed = 0.0;
};

DeviceAssist deviceAssist(const AssistTuning& tuning, bool keyboard);

struct SteeringAssistSettings {
    DeviceAssist stick;
    /// Higher is quicker
    double stickRate = 0.5;
    DeviceAssist keys;
    // Of the keys' ramp, out of the centre and back to it: higher is quicker
    double keyRise = 1.0;
    double keyReturn = 1.0;
    /// Of a held key's steering out of the centre
    double keySensitivity = 1.0;
};

/// @param stickRate the stick's smoothing, 0.35 to 0.75
/// @param keyRise, keyReturn seconds of the keys' ramp out of the centre and back
/// @param keySensitivity how quickly a held key steers, 0.5 to 1.5
SteeringAssistSettings steeringAssistSettings(const AssistTuning& stick, double stickRate,
                                              const AssistTuning& keys, double keyRise = kKeySteerRise,
                                              double keyReturn = kKeySteerReturn,
                                              double keySensitivity = 1.0);

/// The car, as the assist reads it
struct AssistedCar {
    // Of the body (m/s): forwards, and to the left
    double forwards = 0.0;
    double sideways = 0.0;
    /// rad/s, positive to the right
    double turning = 0.0;
    // From the centre of mass to the axles, and between them (m)
    double toFront = 0.0;
    double toRear = 0.0;
    double wheelbase = 0.0;
    /// The front wheels' angle at full lock (rad)
    double lock = 0.0;
    /// Where the front tyres give the most (rad)
    double frontPeak = 0.0;
    /// The pedal, from 0 to 1
    double brake = 0.0;
    /// That the tyres hold at this speed (m/s²)
    double mostSideways = 0.0;
    CarSlip slip;
    /// That the side force bends the front wheels by, positive to the right (rad)
    double frontFlex = 0.0;
    KeyboardSteer keyboard;
};

/// What the player steers with
struct SteeringInput {
    /// A wheel, mouse or touch, straight to the rack
    std::optional<double> direct;
    /// A stick, from -1 to 1
    std::optional<double> stick;
    /// The keys: -1 left, 1 right, 0 none
    std::optional<double> keys;
    /// The pedal
    double brake = 0.0;
};

/// Moves towards a value at a rate that grows with the distance to it: `linearity` 1 makes it steady
class SmoothTowards {
public:
    SmoothTowards(double rate, double linearity, double low, double high, double start);
    double get(double target, double seconds, double rateTimes = 1.0);
    void reset() { state = start_; }

    double state;

private:
    double rate_;
    double linearity_;
    double range_;
    double start_;
};

/// The front tyres' peak slip angle, learned while they corner near their grip on the road. It starts from
/// the tyre data's, and again when that changes.
class PeakSlip {
public:
    /// Degrees
    double update(double data, const CarSlip& slip, double steering, double forwards, double seconds);

private:
    SmoothTowards smoother_{0.12, 0.05, 0.0, 15.0, 0.0};
    double data_ = std::numeric_limits<double>::quiet_NaN();
    double learning_ = 0.0;
};

/// Smoothing rate for a speed (m/s) and a lock (degrees)
double steeringRate(double speed, double lock, double rate, double rateWithSpeed);
/// What the wheels turn to by themselves (degrees) when the rear axle travels `rear` degrees off the heading
double selfSteer(double rear, const DeviceAssist& tuning, double lock);

class SteeringAssist {
public:
    enum class Source { Keyboard, Stick, Direct };

    SteeringAssistSettings settings = steeringAssistSettings({}, 0.5, {});

    /// The player's steering for one step, from -1 to 1
    /// @param stickAssist without it the stick goes straight to the rack
    /// @param car read only while the assist steers
    template <typename Car>
    double steer(const SteeringInput& input, bool stickAssist, Car&& car, double seconds) {
        const double keys = js::sign(input.keys.value_or(0.0));
        const Source source = pick(keys, input);
        source_ = source;
        if (source == Source::Direct || (source == Source::Stick && !stickAssist)) {
            engaged_ = false;
            return source == Source::Stick ? input.stick.value_or(0.0) : input.direct.value_or(0.0);
        }
        if (!engaged_)
            reset();
        engaged_ = true;
        return update(input.stick.value_or(0.0), keys, source == Source::Keyboard, car(input.brake), seconds);
    }

    /// Of the last step: nothing before the first
    std::optional<Source> source() const { return source_; }

    /// Centred, with no slide being caught. The learned peak slip and the source stay.
    void reset();

private:
    Source pick(double keys, const SteeringInput& input) const;
    double update(double stick, double keys, bool keyboard, const AssistedCar& car, double seconds);

    std::optional<Source> source_;
    bool engaged_ = false;
    SmoothTowards keyboard_{7.0, 1.0, -1.0, 1.0, 0.0};
    SmoothTowards steering_{7.0, 0.13, -1.0, 1.0, 0.0};
    SmoothTowards absSteering_{7.0, 0.13, -1.0, 1.0, 0.0};
    SmoothTowards selfSteer_{7.0, 0.13, -1.0, 1.0, 0.0};
    SmoothTowards limit_{11.0, 0.01, 0.0, 32.0, 32.0};
    SmoothTowards grounded_{4.0, 1.0, 0.0, 1.0, 1.0};
    SmoothTowards counter_{12.0, 1.0, 0.0, 1.0, 0.0};
    SmoothTowards slideCatch_{12.0, 1.0, 0.0, 1.0, 0.0};
    PeakSlip peakSlip_;
};

} // namespace lcd
