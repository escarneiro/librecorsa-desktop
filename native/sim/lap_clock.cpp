#include "sim/lap_clock.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// A shorter lap is none (ms)
constexpr double kShortest = 1000.0;

} // namespace

void LapClock::start(double s) {
    *this = LapClock(length_);
    s_ = s;
    distance_ = startedAt_ = s > length_ / 2.0 ? s - length_ : s;
}

bool LapClock::update(double s, double now, const Finish& finish) {
    distance_ += wrapHalf(s - s_, length_);
    s_ = s;
    const int laps = static_cast<int>(std::floor(distance_ / length_));
    if (laps <= laps_ || finishedAt_)
        return false;
    laps_ = laps;
    crossings_.push_back({.laps = laps, .at = now});
    const double lap = (now - lapFrom_) * 1000.0;
    lapFrom_ = now;
    if (lap > kShortest) {
        last_ = js::round(lap);
        if (!best_ || lap < *best_)
            best_ = last_;
    }
    if (laps >= finish.laps || finish.flag) {
        finishedAt_ = now;
        finishLaps_ = static_cast<int>(std::min(static_cast<double>(laps), finish.laps));
    }
    return true;
}

int LapClock::lapsBy(double now) const {
    int most = 0;
    for (const Crossing& crossing : crossings_)
        if (crossing.at <= now)
            most = std::max(most, crossing.laps);
    return most;
}

} // namespace lcd
