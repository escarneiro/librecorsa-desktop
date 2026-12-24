#include "sim/slip_control.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

// How much quicker than the car the wheel slows or speeds up (rad/s²)
constexpr double kLocking = 18.0;
constexpr double kRecovering = 24.0;

double absSlipFor(const AbsAim& aim, double peak, double dryPeak) {
    const double caution = lowGripCaution(aim.grip);
    if (aim.peakShare)
        return peak * *aim.peakShare * caution;
    const double overPeak = aim.drySlip / dryPeak;
    if (overPeak > 1.05 && aim.grip < 0.9) {
        // Settings past the peak come closer to it in the wet
        const double wet = std::clamp((0.9 - aim.grip) / 0.35, 0.0, 1.0);
        return peak * (1.05 + (overPeak - 1.05) * (1.0 - 0.65 * wet)) * caution;
    }
    if (peak < dryPeak) {
        // Settings well below the peak need not shrink as much as it does
        const double scaled = (aim.drySlip * peak) / (peak + (1.0 - peak / dryPeak) * aim.drySlip);
        return scaled * caution;
    }
    return aim.drySlip * (peak / dryPeak) * caution;
}

} // namespace

double lowGripCaution(double grip) {
    const double g = std::clamp(std::isfinite(grip) ? grip : 1.0, 0.05, 1.0);
    if (g >= 0.92)
        return 1.0;
    return 1.0 - 0.24 * std::clamp((0.92 - g) / 0.77, 0.0, 1.0);
}

double absSlip(const AbsAim& aim) {
    return js::max(0.015,
                   absSlipFor(aim, js::max(0.02, aim.peak), js::max(0.02, aim.dryPeak)) * aim.cornering);
}

void stepAbs(AbsChannel& channel, const AbsInput& input, const AbsSettings& settings) {
    const double slowing = js::max(0.0, -input.wheelAcceleration);
    const double coming = ((slowing * input.radius) / js::max(8.0, input.speed)) * settings.lookahead;
    const double slip = input.slip + coming;
    const double wanted = input.wantedSlip;
    const double excess = input.wheelAcceleration + input.carDeceleration;
    const bool recovering = excess > kRecovering;
    // On deep water the pressure may go lower, or the wheel wouldn't spin up again
    const double least =
        settings.least < 0.5 ? settings.least * std::clamp(input.grip * 1.5, 0.12, 1.0) : settings.least;

    if (slip > wanted && !recovering) {
        const double pressure = js::max(least, 1.0 - (slip - wanted) * settings.gain);
        if (pressure < channel.pressure) {
            const double share = 1.0 - js::exp(-settings.rate * settings.releaseShare * input.step);
            channel.pressure =
                std::clamp(channel.pressure + (pressure - channel.pressure) * share, least, 1.0);
            channel.valve = AbsValve::Release;
        } else {
            channel.valve = AbsValve::Hold;
        }
        return;
    }

    const double band = js::max(0.008, 0.14 * wanted);
    if (!recovering && channel.pressure < 0.999 && (input.slip > wanted - band || excess < -kLocking)) {
        channel.valve = AbsValve::Hold;
        return;
    }

    // Gently while the wheel still slips too much
    const double care = recovering && input.slip > wanted * 0.85 ? 0.6 : 1.0;
    const double rate = settings.rate * settings.buildShare * settings.buildScale * care;
    const double next = channel.pressure + (1.0 - channel.pressure) * (1.0 - js::exp(-rate * input.step));
    channel.pressure = next > 0.9995 ? 1.0 : std::clamp(next, 0.0, 1.0);
    channel.valve = AbsValve::Build;
}

double absVent(double phase, double duty, double depth) {
    if (!(depth > 0.0) || !(duty > 0.0) || phase < 0.0 || phase >= duty)
        return 1.0;
    return std::clamp(1.0 - depth * js::sin(std::numbers::pi * (phase / duty)), 0.15, 1.0);
}

TractionAim tractionAim(double drySlip, const DrivenWheel& left, const DrivenWheel& right,
                        double usualAngle) {
    const double dryPeak = js::max(0.03, 0.5 * (left.dryPeak + right.dryPeak));
    // Mostly the wheel that can take less
    const double lower = js::min(left.peak, right.peak);
    const double mean = 0.5 * (left.peak + right.peak);
    const double peak = js::max(0.025, 0.65 * lower + 0.35 * mean);
    const double shrunk = std::clamp(peak / dryPeak, 0.3, 1.15);
    // A setting already well below the peak need not shrink as much
    const double room = js::min(1.0, (0.85 * peak) / js::max(0.03, drySlip));
    const double angle =
        left.peakAngle > 0.0 && right.peakAngle > 0.0 ? js::min(left.peakAngle, right.peakAngle) : usualAngle;
    return {.scale = js::max(shrunk, room) * lowGripCaution(js::min(left.grip, right.grip)),
            .peak = peak,
            .peakAngle = js::max(0.05, angle)};
}

} // namespace lcd
