#include "sim/wipers.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace lcd {

namespace {

/// Strokes a second, out and back
constexpr double kSlow = 0.8;
constexpr double kFast = 1.3;
/// Between two strokes in light rain
constexpr double kRestSeconds = 2.6;

/// A movement smaller than this is none (degrees)
constexpr double kStill = 1e-3;

WiperBlade mirrored(const WiperBlade& blade) {
    WiperBlade out = blade;
    out.pivot[0] = 1.0 - blade.pivot[0];
    out.beside = -blade.beside;
    out.parkDeg = 180.0 - blade.parkDeg;
    out.sweepDeg = -blade.sweepDeg;
    return out;
}

} // namespace

void WiperSwitch::advance(double seconds, double rain, double spray) {
    const double wets = std::clamp(rain, 0.0, 1.0) * 0.55 + std::clamp(spray, 0.0, 1.0) * 0.45;
    mode_ = wets > 0.55 ? Mode::Fast : wets > 0.22 ? Mode::Slow : wets > 0.04 ? Mode::Resting : Mode::Off;
    if (mode_ == Mode::Resting && phase_ == 0.0 && restSeconds_ > 0.0) {
        restSeconds_ = std::max(0.0, restSeconds_ - seconds);
        return;
    }
    // Switched off, a stroke is still ended, but for one that has hardly begun
    if (mode_ == Mode::Off && phase_ <= 0.01) {
        phase_ = 0.0;
        return;
    }
    phase_ += (mode_ == Mode::Fast ? kFast : kSlow) * seconds;
    if (phase_ < 1.0)
        return;
    if (mode_ == Mode::Off || mode_ == Mode::Resting) {
        phase_ = 0.0;
        restSeconds_ = mode_ == Mode::Resting ? kRestSeconds : 0.0;
    } else {
        phase_ -= 1.0;
    }
}

double WiperBlade::degreesAt(double phase) const {
    if (swing.size() > 1) {
        const double at = std::clamp(phase, 0.0, 1.0) * static_cast<double>(swing.size() - 1);
        const auto before = std::min(static_cast<std::size_t>(at), swing.size() - 2);
        return parkDeg +
               sweepDeg * std::lerp(swing[before], swing[before + 1], at - static_cast<double>(before));
    }
    const double out = phase < 0.5 ? phase * 2.0 : (1.0 - phase) * 2.0;
    const double eased = 0.5 - 0.5 * js::cos(std::numbers::pi * std::clamp(out, 0.0, 1.0));
    return parkDeg + sweepDeg * eased;
}

std::vector<double> WiperBlade::turns() const {
    if (swing.size() < 2)
        return {0.5};
    // A blade that rests at an end turns round there once
    constexpr double kSame = 1e-3;
    std::vector<double> out;
    double way = 0.0;
    std::size_t end = 0;
    for (std::size_t i = 1; i < swing.size(); i++) {
        const double moved = swing[i] - swing[end];
        if (way != 0.0 && moved * way < 0.0 && std::abs(moved) > kSame)
            out.push_back(static_cast<double>(end) / static_cast<double>(swing.size() - 1));
        if (std::abs(moved) > kSame) {
            way = moved;
            end = i;
        }
    }
    return out;
}

double WiperBlade::travel() const {
    if (swing.size() < 2)
        return std::abs(sweepDeg) * 2.0;
    double out = 0.0;
    for (std::size_t i = 1; i < swing.size(); i++)
        out += std::abs(swing[i] - swing[i - 1]);
    return out * std::abs(sweepDeg);
}

double WiperBlade::strokeFrom(double phase) const {
    double from = parkDeg;
    for (const double turn : turns())
        if (turn <= phase)
            from = degreesAt(turn);
    return from;
}

double turnedAside(double beside, double distance) {
    return beside == 0.0 ? 0.0 : std::asin(std::clamp(beside / std::max(distance, 1e-6), -1.0, 1.0));
}

std::vector<WiperBlade> usualWipers(const std::string& carClass, bool driverOnLeft) {
    if (carClass == "f1" || carClass == "fs")
        return {};
    std::vector<WiperBlade> out;
    if (carClass == "road")
        out = {{{0.25, -0.02}, 0.12, 0.92, 0.0, 4.0, 100.0}, {{0.7, -0.02}, 0.12, 0.92, 0.0, 4.0, 100.0}};
    else
        out = {{{0.5, -0.03}, 0.18, 0.98, 0.0, 8.0, 150.0}};
    if (driverOnLeft)
        std::ranges::transform(out, out.begin(), mirrored);
    return out;
}

std::vector<WiperSweep> sweepsBetween(const std::vector<WiperBlade>& blades, double from, double to,
                                      double width, double height) {
    std::vector<WiperSweep> out;
    if (from == to)
        return out;
    const auto add = [&](double a, double b) {
        WiperSweep sweep;
        for (const WiperBlade& blade : blades) {
            const BladeArc arc{{blade.pivot[0] * width, blade.pivot[1] * height},
                               blade.inner * height,
                               blade.outer * height,
                               blade.beside * height,
                               blade.degreesAt(a),
                               blade.degreesAt(b)};
            if (!(std::abs(arc.toDeg - arc.fromDeg) < kStill))
                sweep.push_back(arc);
        }
        if (!sweep.empty())
            out.push_back(std::move(sweep));
    };
    // A blade that turned round in between has wiped to the end of its stroke
    std::vector<double> turns;
    for (const WiperBlade& blade : blades)
        std::ranges::copy(blade.turns(), std::back_inserter(turns));
    std::ranges::sort(turns);
    const auto span = [&](double a, double b) {
        for (const double turn : turns)
            if (a < turn && b > turn) {
                add(a, turn);
                a = turn;
            }
        add(a, b);
    };
    if (to > from) {
        span(from, to);
    } else {
        span(from, 1.0);
        span(0.0, to);
    }
    return out;
}

} // namespace lcd
