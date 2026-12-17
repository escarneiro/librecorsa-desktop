#pragma once

#include <array>
#include <cstddef>

/// What the wheel's force does on top of the physics' torque (the web's `ffb-toolbox.ts`), adapted from Adam's
/// FFB Toolbox (adam10603/AC-Adams-FFB-Toolbox, MIT, Adam D., see CREDITS.md). Forces are shares of the wheel's
/// full force.
namespace lcd {

// Downforce compensation: the kingpin's torque grows with the front axle's load, so at speed the air's load would
// make the wheel far heavier than at a hairpin. It is taken back out.

/// Never below this share of the physics' torque
inline constexpr double kDownforceLeast = 0.2;
/// Of the load's smoothing (s): a kerb's spike goes through at the multiplier it found
inline constexpr double kDownforceLoadLag = 0.3;
/// Below this front axle load (N) the fronts are in the air: no compensation
inline constexpr double kDownforceLeastFront = 200.0;

/// (static front load / front load now)^k, never above 1 nor below kDownforceLeast. k 0 is off.
double downforceCompensation(double staticFront, double front, double k);

/// Follows the front axle's load and the air's part of it. Without the air's part is its static load, so braking
/// stays in the force and fuel or another car needs no calibration.
class DownforceCompensator {
public:
    /// @param loads of each wheel (N), front left, front right, rear left, rear right
    /// @param frontDownforce the air's on the front axle (N)
    /// @returns the multiplier
    double step(const std::array<double, 4>& loads, double frontDownforce, double seconds, double k);
    void reset();

    // Smoothed, both fronts (N)
    double front() const { return front_; }
    double withoutAir() const { return front_ - air_; }
    double multiplier() const { return multiplier_; }

private:
    double front_ = 0.0;
    double air_ = 0.0;
    double multiplier_ = 1.0;
    bool primed_ = false;
};

// Collision protection: a hit throws a spike at the rim. A slew limiter starts from the calmest of the last few
// forces and lets the force drift only slowly from there, in an eased band; a falling force still falls fast.

/// One contact keeps it on so long (s)
inline constexpr double kCollisionHold = 1.0;
/// And it fades out over the last part of that (s)
inline constexpr double kCollisionFade = 0.5;
/// The limiter's lag at full protection (s)
inline constexpr double kCollisionLag = 0.22;
/// A falling force is followed at least this fast (share of full protection)
inline constexpr double kCollisionRelease = 0.1;
/// How far the force may stray from the limiter's (share of full force), each way
inline constexpr double kCollisionBand = 0.075;
/// Share of the band over which the limit eases in
inline constexpr double kCollisionEase = 0.5;
/// Forces remembered before a contact
inline constexpr std::size_t kCollisionSeeds = 3;

/// Clamps to [low, high] with rounded shoulders, `ease` times high - low wide, so the result has no corner
double clampEased(double value, double low, double high, double ease);

/// Collision protection of one stream of forces. Idle it gives them as they are.
class CollisionGuard {
public:
    /// A contact: holds the protection for kCollisionHold. A new one starts from the calmest recent force.
    void trigger();
    /// Keeps a running protection from fading (the car is in the air after the hit). Never starts one.
    void sustain();
    /// @param seconds since the last
    /// @returns the force protected
    double step(double force, double seconds);
    void reset();

    /// 0 off to 1, of the last force
    double blend() const { return blend_; }
    bool active() const { return timer_ > 0.0; }

private:
    double blend_ = 0.0;
    double held_ = 0.0;
    double timer_ = 0.0;
    std::array<double, kCollisionSeeds> recent_{};
    std::size_t recentCount_ = 0;
    std::size_t recentNext_ = 0;
};

// Slip and shift cues

/// Share of a cue that comes as soon as its start is crossed
inline constexpr double kCueOnset = 0.3;

/// 0 below `start`, kCueOnset at it (eased in over the first tenth), then up to 1 at `end` by the square
double progressiveCue(double x, double start, double end, double onset = kCueOnset);

/// The slide cue, 0 to 1: fronts past their peak slip, or the rears spinning under power where traction control
/// doesn't catch it. Slips are the tyres' combined slip, 1 at their peak.
double slipCue(double front, double rear, double throttle, bool tractionControl);

/// The shift warning: on once the revs, read a little ahead, reach the shift point, until the next gear
class ShiftCue {
public:
    /// @param rearSlip the rears' combined slip, 1 at their peak
    bool step(double rpm, double gear, double throttle, double rearSlip, double shiftRpm, double seconds);
    void reset();
    bool on() const { return on_; }

private:
    bool on_ = false;
    double lastRpm_;
    double rate_ = 0.0;
    double lastGear_;
    double since_ = 0.0;

public:
    ShiftCue() { reset(); }
};

} // namespace lcd
