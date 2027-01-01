#pragma once

// A computer driver's hands when the car stops doing what the autopilot asks (lc-ai's `control.rs`,
// upstream's `ai-car-control.ts`): a knock starts a reaction time in which the driver holds the wheel and
// lifts; after it the autopilot gets the car back only if it is still within the driver's catch, else it is a
// spin (both feet in until the car stops). A stopped car waits for a gap behind, then rejoins slowly; one
// facing the wrong way turns round at walking pace; one that cannot is moved by the marshals.
#include <cstdint>
#include <limits>
#include <utility>

namespace lcd::v4 {

enum class AiControlMode : std::uint8_t { Racing, Startled, Spinning, Stopped, Rejoining, Retired };

/// What the car is doing, read by the field each step
struct AiControlCarState {
    /// Body velocity: forward, + left
    double vxMs = 0.0;
    double vyMs = 0.0;
    /// + right
    double yawRateRadS = 0.0;
    /// The road's own yaw rate here at this speed (+ right)
    double roadYawRateRadS = 0.0;
    /// Heading against the track's direction, wrapped to ±π
    double headingErrRad = 0.0;
    /// Off the road's centre, + right
    double lateralM = 0.0;
    /// As last driven
    double steer = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    /// A V4 car: a slide counts as a spin only while it grows
    bool v4 = false;
};

struct AiControlInputs {
    double throttle = 0.0;
    double brake = 0.0;
    double analogSteer = 0.0;
};

struct AiControlOutput {
    /// The autopilot drives; otherwise the car is stepped with `inputs`
    bool autopilot = true;
    AiControlInputs inputs;
    /// An extra cap on the autopilot's speed: a rejoin at walking pace
    double speedCapMs = std::numeric_limits<double>::infinity();
};

/// Knocks that start a reaction: a change of yaw rate (rad/s), of lateral speed (m/s), a barrier's impact
/// (m/s)
inline constexpr double kKnockYawRads = 0.18;
inline constexpr double kKnockLateralMs = 0.9;
inline constexpr double kKnockWallMs = 4.0;

class AiCarControl {
public:
    AiCarControl() : AiCarControl(0.25, 0.24) {}
    AiCarControl(double reactionSeconds, double catchSlip)
        : reactionS(reactionSeconds), catchSlipRad(catchSlip) {}

    void reset();
    bool racing() const { return mode == AiControlMode::Racing; }
    /// A spin or a stop (race control may wave a yellow)
    bool incident() const;
    /// A contact or a barrier hit starts the reaction time if the driver is racing; `strong`: a big one
    void knock(const AiControlCarState& state, bool strong);
    void retire() { mode = AiControlMode::Retired; }
    void stall();
    void marshalled();
    /// One step. `clearBehind`: no car is coming up on this stretch (the field's call)
    AiControlOutput update(double dt, const AiControlCarState& s, bool clearBehind);

    AiControlMode mode = AiControlMode::Racing;
    /// The marshals are needed (the field moves the car when the road behind is clear)
    bool needsMarshal = false;
    /// Spins since the start
    std::uint32_t spins = 0;
    double reactionS;
    /// Body slip the driver still catches after the reaction (rad)
    double catchSlipRad;

private:
    void startSpin();

    double timerS_ = 0.0;
    double heldSteer_ = 0.0;
    double heldThrottle_ = 0.0;
    double heldBrake_ = 0.0;
    double stuckS_ = 0.0;
    bool turning_ = false;
    double turnSteer_ = 0.0;
    double sinceRecoveredS_ = std::numeric_limits<double>::infinity();
    AiControlOutput out_;
};

/// A driver's reaction time and catch for an AI skill 0..100 and a seeded draw 0..1
std::pair<double, double> aiControlTraits(double skill, double draw);

} // namespace lcd::v4
