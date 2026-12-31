#include "sim/replay_player.hpp"

#include "sim/replay.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// So close to an end it is there (s)
constexpr double kThere = 0.05;

} // namespace

ReplayPlayer::ReplayPlayer(double start, double end, bool fromStart, bool plays)
    : start_(start), end_(end), time_(fromStart ? start : std::max(start, end - kOpensBefore)),
      before_(time_), playing_(plays) {}

void ReplayPlayer::toggle() {
    if (!playing_) {
        if (speed_ > 0.0 && time_ >= end_ - kThere)
            before_ = time_ = start_;
        else if (speed_ < 0.0 && time_ <= start_ + kThere)
            before_ = time_ = end_;
    }
    playing_ = !playing_;
}

void ReplayPlayer::seek(double time) {
    time_ = std::clamp(time, start_, end_);
}

void ReplayPlayer::playFrom(double time) {
    seek(time);
    before_ = time_;
    moved_ = 0.0;
    speed_ = 1.0;
    playing_ = true;
}

void ReplayPlayer::setSpeed(double speed) {
    speed_ = speed;
    if ((speed < 0.0 && time_ > start_ + kThere) || (speed > 0.0 && time_ < end_ - kThere))
        playing_ = true;
}

void ReplayPlayer::step(int by) {
    playing_ = false;
    seek(time_ + by / Replay::kRate);
}

void ReplayPlayer::advance(double seconds) {
    if (playing_) {
        seek(time_ + seconds * speed_);
        if ((speed_ > 0.0 && time_ >= end_) || (speed_ < 0.0 && time_ <= start_))
            playing_ = false;
    }
    moved_ = time_ - before_;
    before_ = time_;
}

double ReplayPlayer::wheels() const {
    constexpr double kFastest = 4.0;
    return playing_ ? std::clamp(speed_, -kFastest, kFastest) : 0.0;
}

} // namespace lcd
