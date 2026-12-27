#include "render/reflection_pace.hpp"

namespace lcd {

namespace {

constexpr int kSides = 6;
constexpr double kStepMs = 1000.0 / 60.0;
/// While the car stands still
constexpr double kStillStepMs = 1000.0 / 15.0;
/// Which it does if it moved less than this in a round (m)
constexpr double kStill = 0.3;

double squared(double x) {
    return x * x;
}

} // namespace

void ReflectionPace::setRate(Rate rate) {
    if (rate_ == Rate::Off && rate != Rate::Off)
        begun_ = false;
    rate_ = rate;
}

bool ReflectionPace::due(double nowMs, double everyMs) {
    const double since = lastMs_ ? nowMs - *lastMs_ : 0.0;
    // A frame may come a little early
    if (lastMs_ && since < everyMs * 0.9)
        return false;
    // The rhythm holds unless the game fell behind it
    lastMs_ = lastMs_ && since < 2.0 * everyMs ? *lastMs_ + everyMs : nowMs;
    return true;
}

ReflectionPace::Step ReflectionPace::next(double nowMs, const std::array<double, 3>& car) {
    if (rate_ == Rate::Off)
        return {};
    if (!begun_) {
        begun_ = true;
        side_ = 0;
        return {0, kSides, true};
    }
    const int stride = rate_ == Rate::Medium ? 3 : 2;
    if (++framesSinceStep_ < stride)
        return {};
    // Off it goes: at once as often as ever, not after the slow round
    if (still_ && squared(car[0] - (*roundFrom_)[0]) + squared(car[2] - (*roundFrom_)[2]) > kStill * kStill)
        still_ = false;
    if (!due(nowMs, (still_ ? kStillStepMs : kStepMs) * stride))
        return {};
    framesSinceStep_ = 0;
    if (side_ == kSides) {
        side_ = 0;
        return {0, 0, true};
    }
    if (side_ == 0) {
        still_ = roundFrom_ && squared(car[0] - (*roundFrom_)[0]) + squared(car[1] - (*roundFrom_)[1]) +
                                       squared(car[2] - (*roundFrom_)[2]) <
                                   kStill * kStill;
        roundFrom_ = car;
    }
    return {side_++, 1, false};
}

} // namespace lcd
