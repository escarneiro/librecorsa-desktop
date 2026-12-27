#include "sim/qualifying.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <numeric>

namespace lcd {

QualifyingClock::Stage QualifyingClock::update(double seconds, const Frame& frame) {
    // ms, that a lap's time may go back by without a new run
    constexpr double kSameRun = 50.0;
    if (stage_ == Stage::Done)
        return stage_;
    passed_ += js::max(0.0, seconds);
    const bool whole = laps_ && frame.laps > *laps_ && frame.last && *frame.last > 0.0;
    // A new run: a fresh lap is under way
    const bool again = !whole && laps_ && frame.now + kSameRun < lapTime_;
    laps_ = frame.laps;
    lapTime_ = frame.now;
    if (again) {
        if (stage_ == Stage::LastLap)
            return stage_ = Stage::Done;
        tainted_ = false;
    }
    if (whole) {
        if (frame.lastCounts && !tainted_ && (!best_ || *frame.last < *best_))
            best_ = frame.last;
        tainted_ = false;
        if (stage_ == Stage::LastLap)
            return stage_ = Stage::Done;
    }
    if (frame.autopilot || frame.deleted)
        tainted_ = true;
    if (stage_ == Stage::Running && passed_ >= seconds_)
        stage_ = frame.now > 0.0 && !tainted_ ? Stage::LastLap : Stage::Done;
    else if (stage_ == Stage::LastLap && tainted_)
        stage_ = Stage::Done;
    return stage_;
}

double QualifyingClock::left() const {
    return js::max(0.0, seconds_ - passed_);
}

double qualifyingLap(double usual, double pace) {
    // How much of the lap's time a pace under the full one costs
    constexpr double kSlope = 0.65;
    return js::round(usual * (1.0 + kSlope * (1.0 - pace)));
}

std::vector<std::size_t> qualifyingOrder(std::span<const std::optional<double>> laps) {
    std::vector<std::size_t> out(laps.size());
    std::iota(out.begin(), out.end(), std::size_t{0});
    std::ranges::stable_sort(out, [laps](std::size_t a, std::size_t b) {
        return laps[a] && (!laps[b] || *laps[a] < *laps[b]);
    });
    return out;
}

UsualLap::UsualLap(const DrivenCar& like) : car_(like.another()) {
    car_.toFlyingStart();
    car_.autopilotDrives = true;
    car_.autopilot().pace = 1.0;
    laps_ = car_.times().lap;
}

bool UsualLap::drive(int frames) {
    constexpr double kFrame = 1.0 / 120.0;
    // s
    constexpr double kGivesUp = 600.0;
    for (int i = 0; i < frames && !done_; i++) {
        car_.drive(kFrame, {});
        driven_ += kFrame;
        if (car_.times().lap > laps_)
            time_ = car_.times().last;
        done_ = car_.times().lap > laps_ || driven_ >= kGivesUp;
    }
    return done_;
}

} // namespace lcd
