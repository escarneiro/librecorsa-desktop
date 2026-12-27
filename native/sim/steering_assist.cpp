#include "sim/steering_assist.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// Of the smoothing while the keys steer
constexpr double kKeyboardRate = 0.5;
constexpr double kToDegrees = 180.0 / std::numbers::pi;
// Of the front tyres' peak slip that the assist steers to: usually, and at least and at most. The best of a
// corner is left to a wheel or to a stick without the assist.
constexpr double kTargetSlip = 0.85;
constexpr double kLeastTargetSlip = 0.55;
constexpr double kMostTargetSlip = 0.88;
/// Of the stick, shaped, that takes the steering from the keys
constexpr double kStickTakeover = 0.05;
// The car's own key steering goes from slow to fast between these (m/s)
constexpr double kSlowKeys = 60.0 / 3.6;
constexpr double kFastKeys = 200.0 / 3.6;

// The web's helpers, in its order of operations
double clamp01(double v) {
    return clamp(v, 0.0, 1.0);
}
double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}
double lerpInvSat(double v, double a, double b) {
    return clamp01((v - a) / (b - a));
}
double signedPow(double x, double y) {
    return js::sign(x) * js::pow(std::abs(x), y);
}

/// Clamped, easing into the ends over `window`, a share of the range
double clampEased(double v, double low, double high, double window) {
    const double w = window * (high - low);
    const double half = w * 0.5;
    if (v < low - half)
        return low;
    if (v > high + half)
        return high;
    if (v < low + half) {
        const double t = (v - (low - half)) / w;
        return low + t * t * half;
    }
    if (v > high - half) {
        const double t = (v - (high - half) - w) / w;
        return high - t * t * half;
    }
    return v;
}

double ramp(double usual, double seconds) {
    return std::isfinite(seconds) && seconds > 0.0 ? usual / seconds : 1.0;
}

double within(double v, double low, double high, double usual) {
    return std::isfinite(v) ? js::min(high, js::max(low, v)) : usual;
}

} // namespace

double keySteerRate(const KeyboardSteer& car, double speed) {
    const double lo = car.slow;
    const double hi = car.fast;
    if (lo == hi)
        return lo;
    const double u = js::min(1.0, js::max(0.0, (speed - kSlowKeys) / (kFastKeys - kSlowKeys)));
    const double s = u * u * (3.0 - 2.0 * u);
    return lo * js::pow(hi / lo, s);
}

AssistTuning sane(const AssistTuning& tuning) {
    const AssistTuning usual;
    return {within(tuning.selfSteer, 0.0, 1.0, usual.selfSteer),
            within(tuning.damping, 0.0, 1.0, usual.damping), within(tuning.calm, 0.0, 1.0, usual.calm),
            within(tuning.gripMargin, -0.25, 0.03, usual.gripMargin),
            within(tuning.mostSelfSteer, 5.0, 30.0, usual.mostSelfSteer)};
}

DeviceAssist deviceAssist(const AssistTuning& tuning, bool keyboard) {
    const AssistTuning t = sane(tuning);
    const double s = t.selfSteer;
    return {
        .selfSteerResponse = s * 0.5 + 0.12,
        .damping = t.damping * 0.5 + 0.12,
        .mostSelfSteer = t.mostSelfSteer,
        .mostLimitCut = 3.0 * s + 3.5,
        .countersteerResponse = (1.0 - s) * 0.2 + 0.1,
        .targetSlip = js::max(kLeastTargetSlip,
                              js::min(kMostTargetSlip, kTargetSlip - (s - 0.5) * 0.04 + t.gripMargin)),
        // Slower for the keys: a key can't steer by degrees, so at speed a tap stays a nudge
        .rateWithSpeed = (1.0 - t.calm) * 0.2 - (keyboard ? 0.35 : 0.1),
    };
}

SteeringAssistSettings steeringAssistSettings(const AssistTuning& stick, double stickRate,
                                              const AssistTuning& keys, double keyRise, double keyReturn,
                                              double keySensitivity) {
    return {deviceAssist(stick, false),       stickRate,
            deviceAssist(keys, true),         ramp(kKeySteerRise, keyRise),
            ramp(kKeySteerReturn, keyReturn), within(keySensitivity, 0.5, 1.5, 1.0)};
}

SmoothTowards::SmoothTowards(double rate, double linearity, double low, double high, double start)
    : state(start), rate_(rate), linearity_(linearity), range_(high - low), start_(start) {}

double SmoothTowards::get(double target, double seconds, double rateTimes) {
    const double lin2 = linearity_ * linearity_;
    const double rate = ((rate_ * rateTimes) / (1.0 - 1.0 / (lin2 + 1.0 / 0.75))) * 0.5;
    const double diff = std::abs((target - state) / range_);
    const double adjusted = (diff * (1.0 - lin2) + lin2) * rate;
    state += js::sign(target - state) * js::min(diff, seconds * adjusted) * range_;
    return state;
}

double PeakSlip::update(double data, const CarSlip& slip, double steering, double forwards, double seconds) {
    if (!(std::abs(data - data_) < 1e-6)) {
        data_ = data;
        smoother_.state = data;
        learning_ = 0.0;
    }
    // Braking or wheelspin would read low
    if (slip.front > 0.25 && slip.front < 1.5 && forwards > 8.0 && slip.rear > 0.1 && slip.rear < 1.5 &&
        slip.frontOnRoad && slip.frontGrounded && std::abs(steering) > 0.6 && slip.frontRatio < 0.03) {
        double rateTimes = 1.0;
        if (learning_ < 1.5) {
            learning_ += seconds;
            rateTimes = 4.0;
        }
        smoother_.get(clamp(slip.frontAngleDegrees / slip.front, 4.0, 14.0), seconds, rateTimes);
    }
    return smoother_.state;
}

double steeringRate(double speed, double lock, double rate, double rateWithSpeed) {
    // The lock over the angle that a car needs grows with speed
    const double adjusted = lock / js::min(65.0 / (js::max(speed, 8.0) - 7.3) + 3.5, lock);
    return js::pow(adjusted, rateWithSpeed) * rate;
}

double selfSteer(double rear, const DeviceAssist& tuning, double lock) {
    const double exponent = 1.0 + (1.0 - js::log10(10.0 * (tuning.selfSteerResponse * 0.9 + 0.1)));
    const double correction = signedPow(clamp(rear / 72.0, -1.0, 1.0), exponent) * 72.0;
    const double cap = js::min(lock, tuning.mostSelfSteer);
    return clampEased(correction, -cap, cap, 1.0);
}

void SteeringAssist::reset() {
    engaged_ = false;
    for (SmoothTowards* s :
         {&keyboard_, &steering_, &absSteering_, &selfSteer_, &limit_, &grounded_, &counter_, &slideCatch_})
        s->reset();
}

/// A pressed key takes the steering, and keeps it while its ramp comes back and the stick stays centred; a
/// moved stick takes it over, and so does a wheel once the keys' ramp is back at the centre
SteeringAssist::Source SteeringAssist::pick(double keys, const SteeringInput& input) const {
    if (keys != 0.0)
        return Source::Keyboard;
    const bool keyboardBefore = source_ == Source::Keyboard && input.keys.has_value();
    if (keyboardBefore && std::abs(keyboard_.state) > 1e-4)
        return Source::Keyboard;
    if (input.direct)
        return Source::Direct;
    if (input.stick)
        return keyboardBefore && std::abs(*input.stick) <= kStickTakeover ? Source::Keyboard : Source::Stick;
    return input.keys ? Source::Keyboard : Source::Direct;
}

double SteeringAssist::update(double stick, double keys, bool keyboard, const AssistedCar& car, double seconds) {
    const SteeringAssistSettings& set = settings;
    const double lockDeg = car.lock * kToDegrees;
    const double wbFactor = car.wheelbase / 2.5;
    const double speed = js::hypot(car.forwards, car.sideways);

    // The keys first ramp, quicker back to the centre than out of it, at the car's own pace for this speed
    const double kbDir = js::sign(keys);
    const double kbBaseMult = steeringRate(speed, lockDeg, kKeyboardRate, set.keys.rateWithSpeed);
    const double kbInMult = kbBaseMult * keySteerRate(car.keyboard, speed) * set.keySensitivity;
    const double kbOutMult = kbBaseMult * car.keyboard.back;
    const double kbState = keyboard_.state;
    const bool kbCentring = std::abs(kbState) - js::sign(kbState) * kbDir > 0.0;
    const double kb =
        keyboard_.get(kbDir, seconds, kbCentring ? kbOutMult * (1.5 * set.keyReturn) : kbInMult * set.keyRise);

    // Then the rounded smoother that both share
    const double raw = clamp(stick + kb, -1.0, 1.0);
    const double st = steering_.state;
    const bool towardCentre = js::sign(raw) != js::sign(st) || std::abs(raw) < std::abs(st);
    const double rateMult = keyboard ? (towardCentre ? kbOutMult * set.keyReturn : kbInMult)
                                     : steeringRate(speed, lockDeg, set.stickRate, set.stick.rateWithSpeed);
    // Below half rate, back to the centre stays as quick as at half rate
    double centringRate = 1.0;
    if (rateMult > 0.0 && rateMult < 0.5 && towardCentre)
        centringRate = (rateMult * 0.5 + 0.25) / rateMult;
    const double initial = steering_.get(raw, seconds, rateMult * centringRate);
    const double absInitial = absSteering_.get(std::abs(raw), seconds, rateMult * centringRate);

    // Which way the axles travel (degrees, positive to the right)
    const double vx = std::abs(car.forwards);
    const double vRightFront = -car.sideways + car.turning * car.toFront;
    const double vRightRear = -car.sideways - car.turning * car.toRear;
    const double frontAngle = js::atan2(vRightFront, vx) * kToDegrees;
    const double rearAngle = js::atan2(vRightRear, vx) * kToDegrees;
    const double frontSpeed = js::hypot(car.forwards, vRightFront);
    const double assistFadeIn = lerpInvSat(frontSpeed, 2.0 * wbFactor, 6.0 * wbFactor);
    const double midSpeedFade = lerpInvSat(speed, 10.0 * wbFactor, 20.0 * wbFactor);
    const double inputSign = js::sign(initial);

    const double peakDeg =
        peakSlip_.update(car.frontPeak * kToDegrees, car.slip, initial, js::max(0.0, car.forwards), seconds);

    // Straightening: the wheels follow the rear axle's travel, and the turning is damped
    const DeviceAssist& active = keyboard ? set.keys : set.stick;
    const double frontGrounded = grounded_.get(car.slip.frontGrounded ? 1.0 : 0.0, seconds);
    const double selfSteerStrength = js::max(0.25, frontGrounded) * assistFadeIn;
    const double damping = -car.turning * active.damping * 0.15 * (30.0 / lockDeg);
    const double rawSelfSteer = selfSteer(rearAngle, active, lockDeg) / lockDeg + damping;
    const double straightening = clamp(selfSteer_.get(rawSelfSteer, seconds), -2.0, 2.0) * selfSteerStrength;

    // The limit that keeps the front tyres just under their peak slip
    const double targetSlipDeg = peakDeg * clamp(active.targetSlip, kLeastTargetSlip, kMostTargetSlip);
    const double maxLimitReduction =
        lerp(targetSlipDeg * 0.4, targetSlipDeg * 0.75, clamp01(active.mostLimitCut / 10.0));
    const double angleSubLimit = lerp(maxLimitReduction, maxLimitReduction * 0.9, car.brake);
    // The front axle's travel away from the steering
    const double frontAway = clampEased(-inputSign * frontAngle, -lockDeg - 15.0, angleSubLimit,
                                        (angleSubLimit * 0.4) / (lockDeg + 15.0 + angleSubLimit));

    // Steering towards the side the rear slides to: 0 under about 2.9 degrees of slide, 1 past 11.6
    const bool isCountersteering = std::abs(initial) > 1e-6 && inputSign == js::sign(vRightRear);
    const double rawCounter =
        isCountersteering ? clampEased((std::abs(rearAngle) - 4.5) / (10.0 - 4.5), 0.0, 1.0, 0.6) : 0.0;
    const double returnRate = lerp(0.8, 0.3, lerpInvSat(std::abs(frontAngle - rearAngle), 2.0, 10.0));
    const double counter =
        counter_.get(rawCounter, seconds, rawCounter < counter_.state ? returnRate : 1.0) * midSpeedFade;

    const double rearToward = inputSign * rearAngle;
    const double counterMult =
        lerp(lerpInvSat(rearToward, 0.0, 30.0) / 3.0 + 2.0 / 3.0, 1.0, active.countersteerResponse);
    // Less, for the turning that the car has beyond what its grip can give
    const double yawTowardSteer = inputSign * car.turning;
    const double maxYawRate = (1.1 * car.mostSideways) / js::max(5.0, speed);
    const double yawExcessDeg =
        (js::max(0.0, yawTowardSteer - maxYawRate) * car.wheelbase * kToDegrees) / js::max(5.0, speed);
    const double targetInward = targetSlipDeg - frontAway - 2.5 * yawExcessDeg;
    // Along the rear's travel and a margin, but never past the front tyres' peak: on a quick flick the rear
    // still slides from the turn before
    const double targetCounter =
        js::min(targetSlipDeg * (active.countersteerResponse * counterMult * 0.7 + 0.1) + rearToward, targetInward);
    const double complianceDeg = -inputSign * car.frontFlex * kToDegrees;
    const double targetAngle = lerp(clamp(targetInward + complianceDeg, 0.0, lockDeg),
                                    clamp(targetCounter + complianceDeg, 0.0, lockDeg), counter);

    // No limit when travelling sideways or backwards
    const double travelDeg = js::atan2(car.sideways, car.forwards) * kToDegrees;
    const double notForward = js::pow(
        js::sin(clamp(((travelDeg * 2.0) / 3.0) * (std::numbers::pi / 180.0), -std::numbers::pi / 2.0,
                      std::numbers::pi / 2.0)),
        16.0);
    const double limit = lerp(limit_.get(targetAngle, seconds) / lockDeg, 1.0, notForward);

    // A held key slid out under: it gives way to the straightening, which countersteers
    const bool slidingOut = std::abs(initial) > 1e-6 && inputSign != js::sign(vRightRear);
    const double rawSlide = keyboard && slidingOut
                                ? clampEased((std::abs(rearAngle) - peakDeg) / (0.5 * peakDeg), 0.0, 1.0, 0.6)
                                : 0.0;
    const double slide =
        slideCatch_.get(rawSlide, seconds, rawSlide < slideCatch_.state ? 0.5 : 1.0) * midSpeedFade;

    const double processed = clamp(initial * limit * (1.0 - slide) + straightening -
                                       absInitial * straightening * (1.0 - slide),
                                   -1.0, 1.0);
    return clamp(lerp(initial, processed, assistFadeIn), -1.0, 1.0);
}

} // namespace lcd
