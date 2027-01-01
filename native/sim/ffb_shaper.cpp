#include "sim/ffb_shaper.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <stdexcept>

namespace lcd {

namespace {

/// Degrees past the car's lock over which the soft lock builds to full force
constexpr double kSoftLockRamp = 12.0;
/// Below this the minimum force eases in, so the rim doesn't notch across the centre
constexpr double kMinForceEase = 0.02;
/// The kerb buzz follows the front tyres' hits within these (Hz)
constexpr double kKerbLeastHz = 12.0;
constexpr double kKerbMostHz = 70.0;
/// What any kerb gives at least (`everyKerb`), of the hardest's: whole from this speed on (km/h), so far
/// apart its ridges (m), and no quicker than a geared wheel can follow (Hz)
constexpr double kAnyKerb = 0.8;
constexpr double kAnyKerbFrom = 5.0;
constexpr double kAnyKerbWhole = 30.0;
constexpr double kAnyKerbRidge = 1.0;
constexpr double kAnyKerbMostHz = 40.0;
/// A wheel below this load (N) while moving is in the air: a running collision protection stays on
constexpr double kAirborneLoad = 50.0;
/// The rim's speed (degrees/s) where the damper is at its full force
constexpr double kDampingFullSpeed = 600.0;
/// Share of full force the damper may add at most
constexpr double kDampingMost = 0.35;
/// Where the knee starts at a strength of 150 % and more
constexpr double kKneeFloor = 0.7;
/// Above this in g, a crash (the web's `handling-cues.ts`)
constexpr double kCrashG = 10.0;

double finiteOr0(double v) {
    return std::isfinite(v) ? v : 0.0;
}

double curveExponent(double curve) {
    return std::isfinite(curve) && curve > 0.0 ? curve : 1.0;
}

} // namespace

double applyFfbCurve(double force, double curve) {
    const double g = curveExponent(curve);
    const double a = std::abs(force);
    if (g == 1.0 || a == 0.0 || a >= 1.0)
        return force;
    return js::sign(force) * (g > 1.0 ? js::pow(a, g) : 1.0 - js::pow(1.0 - a, 1.0 / g));
}

double unapplyFfbCurve(double force, double curve) {
    const double g = curveExponent(curve);
    const double a = std::abs(force);
    if (g == 1.0 || a == 0.0 || a >= 1.0)
        return force;
    return js::sign(force) * (g > 1.0 ? js::pow(a, 1.0 / g) : 1.0 - js::pow(1.0 - a, g));
}

double ffbCurveSliderValue(double curve) {
    const double v = js::round(-50.0 * js::log2(curve));
    // Without a -0
    return std::isfinite(v) ? v + 0.0 : 0.0;
}

double ffbCurveFromSlider(double value) {
    return js::pow(2.0, -value / 50.0);
}

double ffbKneeStart(double gain) {
    if (!(gain > 1.0))
        return 1.0;
    return 1.0 - (1.0 - kKneeFloor) * js::min(1.0, (gain - 1.0) / 0.5);
}

double applyFfbKnee(double force, double gain) {
    const double k = ffbKneeStart(gain);
    const double a = std::abs(force);
    if (k >= 1.0 || a <= k)
        return force;
    const double w = 1.0 - k;
    return js::sign(force) * (k + w * js::tanh((a - k) / w));
}

double unapplyFfbKnee(double force, double gain) {
    const double k = ffbKneeStart(gain);
    const double a = std::abs(force);
    if (k >= 1.0 || a <= k)
        return force;
    const double w = 1.0 - k;
    return js::sign(force) * (k + w * js::atanh(js::min((a - k) / w, 0.999999)));
}

double shapeFfbForce(double torque, const FfbSettings& settings, std::optional<double> speedKmh) {
    const double f = applyFfbCurve(torque * settings.gain, settings.curve);
    const double a = std::abs(f);
    const double speedGate = speedKmh && std::isfinite(*speedKmh)
                                 ? js::max(0.0, js::min(1.0, (*speedKmh - 1.0) * 0.2))
                                 : 1.0;
    const double minForce = settings.minForce * speedGate;
    if (minForce <= 0.0 || a == 0.0)
        return applyFfbKnee(f, settings.gain);
    const double u = js::min(1.0, a / kMinForceEase);
    return applyFfbKnee(js::sign(f) * (minForce * u * u * (3.0 - 2.0 * u) + (1.0 - minForce) * a), settings.gain);
}

double softLockAt(double rimDegrees, double lock) {
    const double over = std::abs(rimDegrees) - lock / 2.0;
    return over > 0.0 ? -js::sign(rimDegrees) * js::min(1.0, over / kSoftLockRamp) : 0.0;
}

FfbShaped FfbShaper::shape(const FfbTelemetry& car, const FfbSettings& settings, double seconds,
                           std::optional<double> rimDegrees, double carLock) {
    if (car.samples.size() > kMostFfbSamples)
        throw std::length_error("More force samples than a frame takes");
    FfbShaped out;
    // The physics' torque only: the soft lock, damper and vibrations keep their strength
    const double downforce = downforce_.step(car.loads, car.frontDownforce, seconds, settings.downforceComp);
    const double torque = (std::isfinite(car.torque) ? car.torque : 0.0) * downforce;
    const double speedKmh = std::isfinite(car.speedKmh) ? car.speedKmh : 0.0;
    // Collision protection: a barrier touched, a new impact or a crash starts it; in the air after the hit (a
    // wheel unloaded while still moving) it stays on until the car lands
    const bool guarded = settings.collisionGuard;
    const bool newImpact = seen_ && car.wallImpactAt && (!lastImpact_ || *car.wallImpactAt != *lastImpact_);
    lastImpact_ = car.wallImpactAt;
    seen_ = true;
    const bool crash = js::hypot(finiteOr0(car.lateralG), finiteOr0(car.longitudinalG)) > kCrashG;
    bool airborne = false;
    for (const double load : car.loads)
        airborne = airborne || (std::isfinite(load) && load < kAirborneLoad);
    if (!guarded)
        guard_.reset();
    else if (crash || car.wallContact || newImpact)
        guard_.trigger();
    else if (speedKmh > 12.0 && airborne)
        guard_.sustain();
    const double gyroFactor = js::max(0.0, js::min(1.0, (speedKmh - 10.0) / 180.0));
    const double softLock = rimDegrees ? softLockAt(*rimDegrees, carLock) : 0.0;
    // A static damper, one that grows with speed, and one cushioning the soft lock's stop
    double damping = 0.0;
    if (rimDegrees && lastRim_ && seconds > 0.0) {
        const double rim = *rimDegrees;
        const double rimSpeed = (rim - *lastRim_) / seconds;
        const double baseDamp =
            settings.damping > 0.0
                ? settings.damping * kDampingMost + 0.12 * gyroFactor * js::min(1.0, settings.damping * 1.5)
                : 0.0;
        // Turning deeper into the soft lock, so the rim never bounces off it
        const bool inSoftLock = std::abs(rim) > carLock / 2.0 && rimSpeed * rim > 0.0;
        const double lockDamp = inSoftLock ? 0.45 : 0.0;
        damping = -(baseDamp + lockDamp) * js::max(-1.0, js::min(1.0, rimSpeed / kDampingFullSpeed));
    }
    lastRim_ = rimDegrees;
    // The physics' torque filtered, if asked (the soft lock and damper stay immediate), over the samples too,
    // which are what the wheel plays
    const double filter = settings.filter > 0.0 && seconds > 0.0 ? settings.filter : 0.0;
    const auto smooth = [&](double x, double h) {
        if (filter > 0.0)
            filtered_ += (x - filtered_) * (1.0 - js::exp(-h / filter));
        else
            filtered_ = x;
        return filtered_;
    };
    // After the filter: it limits what the wheel plays
    const auto protect = [&](double x, double h) { return guarded ? guard_.step(x, h) : x; };
    double shaped = 0.0;
    if (!car.samples.empty()) {
        const double h = seconds / static_cast<double>(car.samples.size());
        double last = 0.0;
        for (const double sample : car.samples) {
            const double sampleTorque = (std::isfinite(sample) ? sample : 0.0) * downforce;
            last = protect(smooth(shapeFfbForce(sampleTorque, settings, car.speedKmh), h), h);
            double played = last + softLock + damping;
            if (settings.invert)
                played = -played;
            out.samples[out.sampleCount++] = js::round(played * 1e4) / 1e4;
        }
        // Held once the samples run out
        shaped = last;
    } else {
        shaped = protect(smooth(shapeFfbForce(torque, settings, car.speedKmh), seconds), seconds);
    }
    out.collisionGuard = guarded ? guard_.blend() : 0.0;
    out.force = shaped + softLock + damping;
    if (settings.invert)
        out.force = -out.force;
    out.shaped = shaped;

    // As hard as a kerb hits the front tyres, at the rate it does; the rack's own kick comes with the torque
    if (speedKmh > 15.0)
        out.kerb = settings.kerb * js::max(car.frontKerbHits[0], car.frontKerbHits[1]);
    const double hitHz = js::max(car.kerbHitRates[0], car.kerbHitRates[1]);
    if (hitHz > 0.0)
        out.kerbHz = js::min(kKerbMostHz, js::max(kKerbLeastHz, hitHz));
    if (settings.everyKerb && car.frontOnKerb && speedKmh > kAnyKerbFrom) {
        const double share = js::min(1.0, (speedKmh - kAnyKerbFrom) / (kAnyKerbWhole - kAnyKerbFrom));
        out.kerb = js::max(out.kerb, settings.kerb * kAnyKerb * share);
        out.kerbHz = js::min(kAnyKerbMostHz, js::max(kKerbLeastHz, speedKmh / 3.6 / kAnyKerbRidge));
    }
    if (speedKmh > 5.0 && car.absActive)
        out.abs = settings.abs;
    // Off the track the grass shakes the rim
    if (speedKmh > 10.0 && car.frontOnGrass)
        out.rough = js::min(1.0, (speedKmh - 10.0) / 80.0) * settings.kerb;
    // Slides and wheelspin, against the tyres' own peak slip
    const CarSlip slip = carSlip(car.slips);
    const double throttle = std::isfinite(car.throttle) ? car.throttle : 0.0;
    if (speedKmh > 15.0 && settings.slip > 0.0)
        out.slide = slipCue(slip.front, slip.rear, throttle, car.tractionControlActive) * settings.slip;
    // At the revs where the dash calls for a shift
    if (settings.shift > 0.0 && speedKmh > 5.0) {
        if (shiftCue_.step(car.rpm, car.gear, throttle, slip.rear, car.shiftRpm, seconds))
            out.shift = settings.shift;
    } else {
        shiftCue_.reset();
    }
    out.downforceMultiplier = downforce;
    out.gyroFactor = gyroFactor;
    return out;
}

void FfbShaper::reset() {
    downforce_.reset();
    guard_.reset();
    lastImpact_.reset();
    seen_ = false;
    shiftCue_.reset();
    lastRim_.reset();
    filtered_ = 0.0;
}

} // namespace lcd
