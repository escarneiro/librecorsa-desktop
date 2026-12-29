#include "sim/show_cameras.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kPerDegree = kPi / 180.0;

// Round the car for the start: degrees from its nose to its right, metres from its middle, and over its
// floor. Higher at the side, over the roofs of the cars beside it
constexpr double kStartFrom = 28.0;
constexpr double kStartTo = 172.0;
constexpr double kStartNear = 4.6;
constexpr double kStartFar = 5.6;
constexpr double kStartLow = 0.95;
constexpr double kStartHigh = 2.3;
constexpr double kStartFieldOfView = 40.0;
constexpr Vector3 kStartLooks{0.0, 0.45, 0.35};

// Behind the result: one turn in so many seconds, nearer and farther, higher and lower as it goes
constexpr double kResultsTurn = 48.0;
constexpr double kResultsFrom = 32.0;
constexpr double kResultsAway = 6.4;
constexpr double kResultsSwings = 0.6;
constexpr double kResultsHeight = 1.55;
constexpr double kResultsRises = 0.35;
constexpr double kResultsFieldOfView = 38.0;
constexpr Vector3 kResultsLooks{0.0, 0.5, 0.0};

constexpr double kHushes = 1.5;
constexpr double kReturns = 0.35;

ShowView about(const Vector3& from, const Vector3& looks, double fieldOfView, const Vector3& at,
               const Quaternion& turn) {
    return {rotated(from, turn) + at, rotated(looks, turn) + at, fieldOfView};
}

} // namespace

std::optional<double> StartCamera::update(const Frame& frame) {
    if (!frame.atLights) {
        stage_ = Stage::Waits;
        return std::nullopt;
    }
    if (!frame.wanted) {
        // Broken off, it doesn't come back at this start
        if (stage_ == Stage::Films)
            stage_ = Stage::Done;
        return std::nullopt;
    }
    if (stage_ == Stage::Waits) {
        const double room = frame.toLights && frame.lights == 0 ? *frame.toLights - kEndsBefore : -1.0;
        if (frame.lights > 0)
            stage_ = Stage::Done;
        if (room < kShortest)
            return std::nullopt;
        stage_ = Stage::Films;
        elapsed_ = 0.0;
        length_ = js::min(kLongest, room);
    }
    if (stage_ != Stage::Films)
        return std::nullopt;
    elapsed_ += js::max(0.0, std::isfinite(frame.seconds) ? frame.seconds : 0.0);
    if (elapsed_ >= length_ || frame.lights > 0 || !frame.toLights || *frame.toLights <= kEndsBefore) {
        stage_ = Stage::Done;
        return std::nullopt;
    }
    return js::min(1.0, elapsed_ / length_);
}

void StartCamera::reset() {
    stage_ = Stage::Waits;
    elapsed_ = 0.0;
}

ShowView startOrbit(double progress, const Vector3& at, const Quaternion& turn) {
    const double x = js::max(0.0, js::min(1.0, progress));
    const double p = x * x * (3.0 - 2.0 * x);
    const double a = (kStartFrom + (kStartTo - kStartFrom) * p) * kPerDegree;
    const double r = kStartNear + (kStartFar - kStartNear) * p;
    const double h = kStartLow + (kStartHigh - kStartLow) * js::sin(kPi * p);
    // Its right is -x
    return about({-js::sin(a) * r, h, js::cos(a) * r}, kStartLooks, kStartFieldOfView, at, turn);
}

ShowView resultsOrbit(double elapsed, const Vector3& at, const Quaternion& turn) {
    const double round = js::max(0.0, elapsed) / kResultsTurn * kPi * 2.0;
    const double a = kResultsFrom * kPerDegree + round;
    const double r = kResultsAway + kResultsSwings * js::sin(round * 2.0);
    const double h = kResultsHeight + kResultsRises * js::sin(round);
    return about({-js::sin(a) * r, h, js::cos(a) * r}, kResultsLooks, kResultsFieldOfView, at, turn);
}

double ResultsHush::update(bool shown, double seconds) {
    const double dt = std::isfinite(seconds) && seconds > 0.0 ? seconds : 0.0;
    mix_ = js::min(1.0, js::max(0.0, shown ? mix_ - dt / kHushes : mix_ + dt / kReturns));
    // Squared, it fades evenly to the ear
    return mix_ * mix_;
}

} // namespace lcd
