#pragma once

#include <array>

/// The tyres' slip as the driving aids and the player's cues read it (the web's `tyre-slip.ts`)
namespace lcd {

struct WheelSlip {
    /// N
    double load = 0.0;
    /// rad
    double angle = 0.0;
    /// Both slips together, 1 where the tyre gives the most force
    double combined = 0.0;
    /// Negative when braking
    double ratio = 0.0;
    /// Not on a kerb, grass or run-off
    bool onRoad = true;
};

/// Means are weighted by load
struct CarSlip {
    /// Without sign
    double frontAngleDegrees = 0.0;
    double front = 0.0;
    double rear = 0.0;
    double all = 0.0;
    /// Only the part of `all` that is from braking
    double braking = 0.0;
    /// The larger front slip ratio, without sign
    double frontRatio = 0.0;
    bool frontOnRoad = true;
    /// At least one front wheel carries load
    bool frontGrounded = true;
};

/// Front left, front right, rear left, rear right
CarSlip carSlip(const std::array<WheelSlip, 4>& wheels);

// Margins of the keys' pedal help, adapted from AC-Advanced-Gamepad-Assist 1.5.5 by Adam D. (MIT, see
// CREDITS.md). `strength` is the help's, from 0 to 1.

/// The slip past the peak that the driven tyres may have before the throttle key eases off, below 0 for
/// before it
double keyThrottleAllowance(double speedKmh, double strength = 0.5);
/// How far below the peak the brake key eases off
double keyBrakeMargin(double strength = 0.5);

} // namespace lcd
