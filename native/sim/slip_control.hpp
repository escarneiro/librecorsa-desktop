#pragma once

#include <optional>

/// The slip that ABS and traction control aim for, and the ABS valves (the web's `brake-hydraulics.ts`). Both
/// follow each tyre's own peak, which comes sooner in the wet. Slips are without sign.
namespace lcd {

/// How much of the dry slip to aim for when the tyre's `grip` is below its 1 of warm and dry
double lowGripCaution(double grip);

struct AbsAim {
    /// Where the tyre brakes hardest now
    double peak = 0.0;
    /// And when warm and dry
    double dryPeak = 0.0;
    /// 1 when warm and dry
    double grip = 1.0;
    /// Less for a rear wheel that also corners
    double cornering = 1.0;
    /// The setting as a share of the peak (endurance cars)
    std::optional<double> peakShare = std::nullopt;
    /// The setting as a slip when dry, without `peakShare`
    double drySlip = 0.0;
};
double absSlip(const AbsAim& aim);

enum class AbsValve { Build, Hold, Release };

struct AbsInput {
    /// Of the braking wheel
    double slip = 0.0;
    /// From `absSlip`
    double wantedSlip = 0.0;
    /// The wheel's, negative when it slows (rad/s²)
    double wheelAcceleration = 0.0;
    /// The car's, as the wheel's without slip would be (rad/s²)
    double carDeceleration = 0.0;
    /// m
    double radius = 0.0;
    /// m/s
    double speed = 0.0;
    double grip = 1.0;
    /// s
    double step = 0.0;
};

/// How a car's ABS is set
struct AbsSettings {
    /// Hz
    double rate = 0.0;
    // Shares of `rate`
    double releaseShare = 0.0;
    double buildShare = 0.0;
    double buildScale = 1.0;
    /// Pressure taken off for each slip too much
    double gain = 0.0;
    /// The least pressure it leaves
    double least = 0.0;
    /// How far ahead it looks (s)
    double lookahead = 0.0;
};

/// One wheel's
struct AbsChannel {
    /// The share of the driver's pressure it lets through
    double pressure = 1.0;
    AbsValve valve = AbsValve::Build;
};
void stepAbs(AbsChannel& channel, const AbsInput& input, const AbsSettings& settings);

/// The share of the pressure left while the pump lets some of it out at the start of each cycle
/// @param phase of the cycle, from 0 to 1
/// @param duty the part of the cycle that it does so for
/// @param depth the share let out at most
double absVent(double phase, double duty, double depth);

/// A driven wheel as the traction control sees it
struct DrivenWheel {
    /// Where the tyre drives hardest now
    double peak = 0.0;
    double dryPeak = 0.0;
    double grip = 1.0;
    /// Of its sideways peak (rad), or 0 when not known
    double peakAngle = 0.0;
};
struct TractionAim {
    /// Times the setting's dry slip
    double scale = 1.0;
    double peak = 0.0;
    /// rad
    double peakAngle = 0.0;
};
/// `drySlip` is the setting, and `usualAngle` (rad) is for tyres whose `peakAngle` isn't known
TractionAim tractionAim(double drySlip, const DrivenWheel& left, const DrivenWheel& right, double usualAngle);

} // namespace lcd
