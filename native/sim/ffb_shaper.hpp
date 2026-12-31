#pragma once

#include "sim/ffb_toolbox.hpp"
#include "sim/tyre_slip.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>

/// The wheel's force worked out from the car (the web's `ffb-shaper.ts`): the physics' steering torque with the
/// player's strength, curve and minimum force, its filter and collision protection, the soft lock past the
/// car's steering lock, the damper, and the levels of the vibrations (kerbs, ABS, grass, slides, the shift
/// warning). Forces are shares of the wheel's full force, + to the right.
namespace lcd {

/// Rate of the kerb buzz (Hz) where the physics gives none
inline constexpr double kKerbBuzzHz = 40.0;

/// The curve on |force| (the exponent g, 1 straight): above 1 light forces stay lighter, below 1 they are
/// lifted, with a finite slope at the centre. |force| of 1 and more stays as it is.
double applyFfbCurve(double force, double curve);
/// Its inverse
double unapplyFfbCurve(double force, double curve);
/// The curve as the settings' slider shows it, -50 to 50, + lifting light forces
double ffbCurveSliderValue(double curve);
double ffbCurveFromSlider(double value);

/// Where the soft knee starts for a strength (`gain`): 1, none, up to 1; 0.7 from 1.5 on
double ffbKneeStart(double gain);
/// Straight up to the knee, then eased (tanh) towards full force, never past it
double applyFfbKnee(double force, double gain);
double unapplyFfbKnee(double force, double gain);

/// What the player sets, as the web version's defaults for a belt or gear driven base like the G29
struct FfbSettings {
    /// 0 to 2, 1 the physics' torque at full scale
    double gain = 1.0;
    /// 0 to 0.2: lifts small forces over a belt's or gears' own friction
    double minForce = 0.05;
    /// 0.5 to 2, see applyFfbCurve
    double curve = 1.0;
    /// The force's filter (s), 0 to 0.05; 0 none
    double filter = 0.0;
    /// For a wheel whose driver pulls the other way
    bool invert = false;
    /// Through a hit
    bool collisionGuard = true;
    /// 0 to 1, see downforceCompensation
    double downforceComp = 0.0;
    /// 0 to 1, against fast turns of the rim
    double damping = 0.1;
    // Vibrations, 0 to 1
    double kerb = 0.35;
    double abs = 0.2;
    double slip = 1.0;
    double shift = 0.0;
    /// Every kerb under a front tyre shakes the rim, not only those whose shape hits it hard (the web's way):
    /// many an imported circuit's are too smooth for that
    bool everyKerb = false;
};

/// Steering torque to the rim's force: strength, curve, minimum force, then the knee above 100 %. With a speed
/// the minimum force is off at a standstill and comes in up to 6 km/h, so a parked wheel never jumps.
double shapeFfbForce(double torque, const FfbSettings& settings, std::optional<double> speedKmh = std::nullopt);

/// The soft lock's spring once the rim turns past `lock`, the car's lock to lock (degrees)
double softLockAt(double rimDegrees, double lock);

/// What the shaper needs of the car, as the web version's telemetry has it
struct FfbTelemetry {
    /// The steering's torque on the rim, -1 to 1, + to the right
    double torque = 0.0;
    /// The same at 500 Hz since the last time, if the physics gives them
    std::span<const double> samples;
    /// Wheels' loads (N): front left, front right, rear left, rear right
    std::array<double, 4> loads{};
    /// The air's on the front axle (N)
    double frontDownforce = 0.0;
    double speedKmh = 0.0;
    double lateralG = 0.0;
    double longitudinalG = 0.0;
    /// When the latest barrier impact was (ms of the drive), if there was one
    std::optional<double> wallImpactAt;
    bool wallContact = false;
    /// How hard a kerb hits the front tyres, 0 to 1, and how often each side's tyres are hit (Hz)
    std::array<double, 2> frontKerbHits{};
    std::array<double, 2> kerbHitRates{};
    /// A front tyre that carries load is on a kerb
    bool frontOnKerb = false;
    bool frontOnGrass = false;
    bool absActive = false;
    bool tractionControlActive = false;
    double throttle = 0.0;
    double rpm = 0.0;
    double gear = 0.0;
    /// Each tyre's, for the slide cue
    std::array<WheelSlip, 4> slips{};
    /// Where the car's shift lights are all lit
    double shiftRpm = 0.0;
};

/// The most samples a frame of the shaper takes
inline constexpr std::size_t kMostFfbSamples = 16;

struct FfbShaped {
    /// The rim's force, |force| above 1 clipped by the wheel, inverted when the player asked
    double force = 0.0;
    /// The physics' part, before the soft lock, the damper and inverting
    double shaped = 0.0;
    /// The samples as the wheel plays them, rounded to 1e-4
    std::array<double, kMostFfbSamples> samples{};
    std::size_t sampleCount = 0;
    // Vibrations' levels, 0 to 1, and the kerb buzz's rate (Hz)
    double kerb = 0.0;
    double kerbHz = kKerbBuzzHz;
    double abs = 0.0;
    double rough = 0.0;
    double slide = 0.0;
    double shift = 0.0;
    /// On the physics' torque, 1 for none
    double downforceMultiplier = 1.0;
    /// Collision protection's strength, 0 off to 1
    double collisionGuard = 0.0;
    /// 0 to 1 with speed: the share of the speed's damper
    double gyroFactor = 0.0;
};

/// The force's own state between frames. `reset` out of the car, so that the next frame starts afresh.
class FfbShaper {
public:
    /// @param seconds since the last, 0 for the first
    /// @param rimDegrees the rim's angle (+ to the right), if a wheel steers
    /// @param carLock the car's steering wheel lock to lock (degrees)
    /// @throws std::length_error with more than kMostFfbSamples samples
    FfbShaped shape(const FfbTelemetry& car, const FfbSettings& settings, double seconds,
                    std::optional<double> rimDegrees, double carLock);
    void reset();

    const DownforceCompensator& downforce() const { return downforce_; }
    const CollisionGuard& guard() const { return guard_; }

private:
    DownforceCompensator downforce_;
    CollisionGuard guard_;
    ShiftCue shiftCue_;
    /// The latest barrier impact seen, and whether a frame was seen since the reset
    std::optional<double> lastImpact_;
    bool seen_ = false;
    std::optional<double> lastRim_;
    double filtered_ = 0.0;
};

} // namespace lcd
