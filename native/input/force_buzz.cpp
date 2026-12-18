#include "input/force_buzz.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kTurn = 2.0 * std::numbers::pi;
/// The kerb buzz's phase moves on by no more than this time at once (s)
constexpr double kLongestKerbStep = 0.05;
/// How fast the grass's noise follows its random values
constexpr double kNoiseFollow = 0.18;

double sign(double x) {
    return x > 0.0 ? 1.0 : x < 0.0 ? -1.0 : 0.0;
}

} // namespace

double ForceBuzz::random() {
    // xorshift32: the noise needs no more
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return seed_ / 4294967296.0;
}

double ForceBuzz::at(double now, const ForceCues& cues) {
    const double kerbStep = kerbStarted_ ? std::clamp(now - kerbLast_, 0.0, kLongestKerbStep) : 0.0;
    kerbStarted_ = true;
    kerbLast_ = now;
    kerbPhase_ = std::fmod(kerbPhase_ + kTurn * cues.kerbHz * kerbStep, kTurn);
    noise_ = cues.rough > 0.0 ? noise_ + (random() * 2.0 - 1.0 - noise_) * kNoiseFollow : 0.0;
    return kKerbAmplitude * cues.kerb * std::sin(kerbPhase_) +
           kAbsAmplitude * cues.abs * sign(std::sin(kTurn * kAbsHz * now)) +
           kSlideAmplitude * cues.slide * std::sin(kTurn * kSlideHz * now) +
           kRoughAmplitude * cues.rough * (0.65 * std::sin(kTurn * kRoughHz * now) + 0.35 * noise_) +
           kShiftAmplitude * cues.shift * std::sin(kTurn * kShiftHz * now);
}

} // namespace lcd
