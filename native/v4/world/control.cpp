#include "v4/world/control.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <numbers>

namespace lcd::v4 {

namespace {

constexpr double kSpinSlipRad = 0.42;
constexpr double kSpinYawErrRads = 1.6;
/// V4: a car turning too fast is a spin only past this slip with its turn still adding to it
constexpr double kSpinGrowsSlipRad = 0.2;
constexpr double kStoppedMs = 3.0;
constexpr double kMinStopS = 1.2;
constexpr double kRejoinCapMs = 12.0;
constexpr double kRejoinRampS = 5.0;
constexpr double kWrongWayRad = 1.22;
constexpr double kTurnDoneRad = 0.6;
constexpr double kTurnCapMs = 6.0;
constexpr double kMarshalAfterS = 9.0;
constexpr double kRejoinStuckMs = 8.0;
constexpr double kResettleS = 0.4;

} // namespace

void AiCarControl::reset() {
    mode = AiControlMode::Racing;
    timerS_ = 0.0;
    stuckS_ = 0.0;
    turning_ = false;
    turnSteer_ = 0.0;
    needsMarshal = false;
    spins = 0;
    sinceRecoveredS_ = std::numeric_limits<double>::infinity();
}

bool AiCarControl::incident() const {
    return mode == AiControlMode::Spinning || mode == AiControlMode::Stopped ||
           (mode == AiControlMode::Rejoining && timerS_ < 2.0);
}

void AiCarControl::knock(const AiControlCarState& state, bool strong) {
    if (mode != AiControlMode::Racing || (sinceRecoveredS_ < kResettleS && !strong))
        return;
    mode = AiControlMode::Startled;
    timerS_ = reactionS;
    heldSteer_ = state.steer;
    heldThrottle_ = js::min(state.throttle, 0.3);
    heldBrake_ = state.brake;
}

void AiCarControl::stall() {
    if (mode != AiControlMode::Racing)
        return;
    mode = AiControlMode::Stopped;
    timerS_ = 0.0;
    stuckS_ = 0.0;
}

void AiCarControl::marshalled() {
    needsMarshal = false;
    mode = AiControlMode::Rejoining;
    timerS_ = 0.0;
    stuckS_ = 0.0;
}

void AiCarControl::startSpin() {
    mode = AiControlMode::Spinning;
    spins++;
}

AiControlOutput AiCarControl::update(double dt, const AiControlCarState& s, bool clearBehind) {
    out_.autopilot = true;
    out_.speedCapMs = std::numeric_limits<double>::infinity();
    const double speed = jsHypot(s.vxMs, s.vyMs);
    const double slip = speed > 5.0 ? std::fabs(exact::atan2(s.vyMs, js::max(0.1, std::fabs(s.vxMs)))) +
                                          (s.vxMs < 0.0 ? std::numbers::pi / 2.0 : 0.0)
                                    : 0.0;
    const double yawErr = std::fabs(s.yawRateRadS - s.roadYawRateRadS);
    // A V4 car swinging back, or not yet sliding, is its driver's to catch
    const bool spinYaw =
        !s.v4 || (slip > kSpinGrowsSlipRad && (s.yawRateRadS - s.roadYawRateRadS) * s.vyMs > 0.0);

    sinceRecoveredS_ += dt;
    switch (mode) {
    case AiControlMode::Racing:
        if (speed > 12.0 && (slip > kSpinSlipRad || (yawErr > kSpinYawErrRads && spinYaw)))
            startSpin();
        break;
    case AiControlMode::Startled:
        timerS_ -= dt;
        if (timerS_ <= 0.0) {
            const double caught = s.v4 ? kSpinSlipRad : catchSlipRad;
            if (slip < caught && (yawErr < 0.9 * kSpinYawErrRads || !spinYaw)) {
                mode = AiControlMode::Racing;
                sinceRecoveredS_ = 0.0;
            } else {
                startSpin();
            }
        } else if (slip > kSpinSlipRad * 1.3) {
            startSpin();
        }
        break;
    case AiControlMode::Spinning:
        if (speed > 15.0 && slip < 0.12 && std::fabs(s.headingErrRad) < 0.5 && yawErr < 0.4) {
            mode = AiControlMode::Racing;
        } else if (speed < kStoppedMs) {
            mode = AiControlMode::Stopped;
            timerS_ = 0.0;
            stuckS_ = 0.0;
        }
        break;
    case AiControlMode::Stopped:
        timerS_ += dt;
        if (timerS_ >= kMinStopS && clearBehind) {
            mode = AiControlMode::Rejoining;
            timerS_ = 0.0;
            stuckS_ = 0.0;
        }
        break;
    case AiControlMode::Rejoining: {
        timerS_ += dt;
        const double headingErr = std::fabs(s.headingErrRad);
        turning_ = headingErr > kWrongWayRad || (turning_ && headingErr > kTurnDoneRad);
        if (!turning_)
            turnSteer_ = 0.0;
        const bool wrongWay = turning_;
        stuckS_ = speed < kRejoinStuckMs || wrongWay ? stuckS_ + dt : 0.0;
        if (stuckS_ > kMarshalAfterS || timerS_ > kRejoinRampS + kMarshalAfterS)
            needsMarshal = true;
        if (wrongWay) {
            timerS_ = 0.0;
            if (turnSteer_ == 0.0) {
                const bool backwards = headingErr > std::numbers::pi / 2.0;
                turnSteer_ =
                    backwards ? (s.lateralM > 0.0 ? 1.0 : -1.0) : (s.headingErrRad > 0.0 ? 1.0 : -1.0);
            }
            out_.autopilot = false;
            out_.inputs = {speed < kTurnCapMs ? 1.0 : 0.0, 0.0, turnSteer_};
        } else {
            out_.speedCapMs = kRejoinCapMs + (timerS_ / kRejoinRampS) * 80.0;
            if (timerS_ > kRejoinRampS && speed > 20.0) {
                mode = AiControlMode::Racing;
                needsMarshal = false;
            }
        }
        break;
    }
    case AiControlMode::Retired:
        break;
    }

    switch (mode) {
    case AiControlMode::Startled:
        out_.autopilot = false;
        out_.inputs = {heldThrottle_, heldBrake_, heldSteer_};
        break;
    case AiControlMode::Spinning:
    case AiControlMode::Retired:
    case AiControlMode::Stopped:
        out_.autopilot = false;
        out_.inputs = {0.0, 1.0, 0.0};
        break;
    default:
        break;
    }
    return out_;
}

std::pair<double, double> aiControlTraits(double skill, double draw) {
    const double k = js::min(1.0, js::max(0.0, skill / 100.0));
    return {0.36 - 0.19 * k + (draw - 0.5) * 0.08, 0.17 + 0.11 * k};
}

} // namespace lcd::v4
