#include "sim/lap_clock.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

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
    crossings_.push_back({.laps = laps,
                          .at = now,
                          .lap = (now - lapFrom_) * 1000.0,
                          .counts = !std::exchange(spoilt_, false)});
    lapFrom_ = now;
    note(crossings_.back());
    if (laps >= finish.laps || finish.flag) {
        finishedAt_ = now;
        finishLaps_ = static_cast<int>(std::min(static_cast<double>(laps), finish.laps));
    }
    return true;
}

void LapClock::note(const Crossing& crossing) {
    if (!(crossing.lap > kShortest))
        return;
    last_ = js::round(crossing.lap);
    if (crossing.counts && (!best_ || crossing.lap < *best_))
        best_ = last_;
}

void LapClock::goBack(double s, double now, std::optional<double> distance) {
    distance_ =
        distance ? js::round((*distance - s) / length_) * length_ + s : distance_ + wrapHalf(s - s_, length_);
    s_ = s;
    laps_ = std::max(0, static_cast<int>(std::floor(distance_ / length_)));
    if (finishedAt_ && now < *finishedAt_) {
        finishedAt_.reset();
        finishLaps_ = 0;
    }
    if (std::erase_if(crossings_, [this](const Crossing& crossing) { return crossing.laps > laps_; }) > 0) {
        last_.reset();
        best_.reset();
        for (const Crossing& crossing : crossings_)
            note(crossing);
        lapFrom_ = crossings_.empty() ? 0.0 : crossings_.back().at;
    }
    lapFrom_ = std::min(lapFrom_, now);
}

int LapClock::lapsBy(double now) const {
    int most = 0;
    for (const Crossing& crossing : crossings_)
        if (crossing.at <= now)
            most = std::max(most, crossing.laps);
    return most;
}

} // namespace lcd
