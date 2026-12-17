#include "sim/ffb_toolbox.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

namespace lcd {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// Seconds that the shift cue reads the revs ahead: time to react
constexpr double kShiftAhead = 0.3;
/// Of the revs' rate (s)
constexpr double kShiftRateLag = 0.1;
/// After a shift or a lift the cue waits this long (s)
constexpr double kShiftRearm = 0.1;
/// While the rears spin this far past their peak the revs aren't the car's speed
constexpr double kShiftMostRearSlip = 1.5;
// Front tyres' slide and rear tyres' wheelspin cues, as combined slip
constexpr double kFrontSlideStart = 0.95;
constexpr double kFrontSlideEnd = 1.5;
constexpr double kRearSpinStart = 1.0;
constexpr double kRearSpinEnd = 1.6;
/// Above which rear slip counts as wheelspin
constexpr double kSpinThrottle = 0.05;

bool finite(double v) {
    return std::isfinite(v);
}

double smoothStep01(double x) {
    const double u = js::max(0.0, js::min(1.0, x));
    return u * u * (3.0 - 2.0 * u);
}

} // namespace

double downforceCompensation(double staticFront, double front, double k) {
    if (!(k > 0.0) || !finite(staticFront) || !finite(front))
        return 1.0;
    if (staticFront <= 0.0 || front < kDownforceLeastFront)
        return 1.0;
    const double ratio = staticFront / front;
    if (ratio >= 1.0)
        return 1.0;
    return js::max(kDownforceLeast, js::pow(ratio, js::min(1.0, k)));
}

double DownforceCompensator::step(const std::array<double, 4>& loads, double frontDownforce, double seconds,
                                  double k) {
    const double left = loads[0];
    const double right = loads[1];
    if (!(k > 0.0) || !finite(left) || !finite(right)) {
        reset();
        return 1.0;
    }
    const double front = js::max(0.0, left) + js::max(0.0, right);
    const double air = finite(frontDownforce) ? js::max(0.0, frontDownforce) : 0.0;
    if (!primed_ || !(seconds > 0.0)) {
        if (!primed_) {
            front_ = front;
            air_ = air;
            primed_ = true;
        }
    } else {
        const double a = 1.0 - js::exp(-seconds / kDownforceLoadLag);
        front_ += (front - front_) * a;
        air_ += (air - air_) * a;
    }
    multiplier_ = downforceCompensation(front_ - air_, front_, k);
    return multiplier_;
}

void DownforceCompensator::reset() {
    front_ = 0.0;
    air_ = 0.0;
    primed_ = false;
    multiplier_ = 1.0;
}

double clampEased(double value, double low, double high, double ease) {
    const double w = js::max(0.0, ease) * (high - low);
    if (!(w > 0.0))
        return js::max(low, js::min(high, value));
    const double half = w * 0.5;
    if (value <= low - half)
        return low;
    if (value >= high + half)
        return high;
    if (value < low + half) {
        const double t = (value - (low - half)) / w;
        return low + t * t * half;
    }
    if (value > high - half) {
        const double t = (high + half - value) / w;
        return high - t * t * half;
    }
    return value;
}

void CollisionGuard::trigger() {
    // A contact still held keeps its limiter; a new one starts from the calmest force before the hit
    if (timer_ < kCollisionFade * 0.5 && recentCount_ > 0) {
        double seed = recent_[0];
        for (std::size_t i = 1; i < recentCount_; i++)
            if (std::abs(recent_[i]) < std::abs(seed))
                seed = recent_[i];
        held_ = seed;
    }
    timer_ = kCollisionHold;
}

void CollisionGuard::sustain() {
    if (timer_ > 0.0)
        timer_ = kCollisionHold;
}

double CollisionGuard::step(double force, double seconds) {
    double blend = smoothStep01(timer_ / kCollisionFade);
    double out = force;
    if (blend > 1e-6) {
        // A falling force is let down quickly, so a high one is never held
        if (std::abs(force) < std::abs(held_) * 0.999)
            blend = js::min(blend, kCollisionRelease);
        if (seconds > 0.0)
            held_ += (force - held_) * (1.0 - js::exp(-seconds / (kCollisionLag * blend)));
        out = clampEased(force, held_ - kCollisionBand, held_ + kCollisionBand, kCollisionEase);
    } else {
        blend = 0.0;
        held_ = force;
    }
    blend_ = blend;
    if (seconds > 0.0)
        timer_ = js::max(0.0, timer_ - seconds);
    recent_[recentNext_] = force;
    recentNext_ = (recentNext_ + 1) % kCollisionSeeds;
    recentCount_ = recentCount_ + 1 < kCollisionSeeds ? recentCount_ + 1 : kCollisionSeeds;
    return out;
}

void CollisionGuard::reset() {
    blend_ = 0.0;
    held_ = 0.0;
    timer_ = 0.0;
    recent_.fill(0.0);
    recentCount_ = 0;
    recentNext_ = 0;
}

double progressiveCue(double x, double start, double end, double onset) {
    if (!finite(x) || !(x >= start) || !(end > start))
        return 0.0;
    const double p = js::min(1.0, (x - start) / (end - start));
    const double fadeIn = smoothStep01(p / 0.1);
    return onset * fadeIn + (1.0 - onset) * p * p;
}

double slipCue(double front, double rear, double throttle, bool tractionControl) {
    const double fronts = progressiveCue(front, kFrontSlideStart, kFrontSlideEnd);
    const double rears =
        throttle > kSpinThrottle && !tractionControl ? progressiveCue(rear, kRearSpinStart, kRearSpinEnd) : 0.0;
    return js::max(fronts, rears);
}

bool ShiftCue::step(double rpm, double gear, double throttle, double rearSlip, double shiftRpm, double seconds) {
    if (!finite(rpm) || !finite(gear) || !finite(shiftRpm) || shiftRpm <= 0.0) {
        reset();
        return false;
    }
    if (finite(lastRpm_) && seconds > 0.0) {
        const double a = 1.0 - js::exp(-seconds / kShiftRateLag);
        rate_ += ((rpm - lastRpm_) / seconds - rate_) * a;
    }
    lastRpm_ = rpm;
    const bool canShift = gear >= 1.0 && throttle > 0.01 && !(rearSlip > kShiftMostRearSlip);
    if (gear != lastGear_ || !canShift) {
        // A new gear's drop in revs mustn't read as a falling rate in the next
        if (gear != lastGear_)
            rate_ = 0.0;
        lastGear_ = gear;
        on_ = false;
        since_ = 0.0;
        return false;
    }
    since_ += js::max(0.0, seconds);
    if (!on_ && since_ > kShiftRearm)
        on_ = rpm + js::max(0.0, rate_) * kShiftAhead >= shiftRpm;
    return on_;
}

void ShiftCue::reset() {
    on_ = false;
    lastRpm_ = kNaN;
    rate_ = 0.0;
    lastGear_ = kNaN;
    since_ = 0.0;
}

} // namespace lcd
