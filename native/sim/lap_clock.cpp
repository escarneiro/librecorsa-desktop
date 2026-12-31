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
    if (!crossing.lap || !(*crossing.lap > kShortest))
        return;
    last_ = js::round(*crossing.lap);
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

void LapClock::resume(double s, double distance, double now, const std::vector<std::optional<double>>& laps,
                      std::optional<double> best) {
    const double startedAt = startedAt_;
    *this = LapClock(length_);
    s_ = s;
    distance_ = distance;
    startedAt_ = startedAt;
    laps_ = std::max(0, static_cast<int>(std::floor(distance / length_)));
    // One that nobody timed counts as long as the others
    double all = 0.0;
    int known = 0;
    for (const std::optional<double>& lap : laps) {
        if (lap && *lap > 0.0) {
            all += *lap;
            known++;
        }
    }
    const double usual = known > 0 ? all / known : 0.0;
    double end = 0.0;
    for (int i = 0; i < laps_; i++) {
        const auto at = static_cast<std::size_t>(i);
        const std::optional<double> lap = at < laps.size() ? laps[at] : std::nullopt;
        end = js::min(now, end + lap.value_or(usual) / 1000.0);
        crossings_.push_back({.laps = i + 1, .at = end, .lap = lap, .counts = lap.has_value()});
        if (lap && *lap > kShortest)
            last_ = lap;
    }
    best_ = best;
    lapFrom_ = now;
    spoilt_ = true;
}

bool LapClock::finishAfter(int laps) {
    if (finishedAt_ || laps_ < laps)
        return false;
    const auto crossing = std::ranges::find(crossings_, laps, &Crossing::laps);
    if (crossing == crossings_.end())
        return false;
    finishedAt_ = crossing->at;
    finishLaps_ = laps;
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
