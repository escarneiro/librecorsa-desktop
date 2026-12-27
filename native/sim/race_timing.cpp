#include "sim/race_timing.hpp"

#include "core/jsmath.hpp"
#include "sim/race_order.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// Slower cars count as fast as this for the way from one place to the next (m/s)
constexpr double kSlowest = 5.0;
constexpr std::size_t kMostPlaces = 4000;
/// Between a car's own times (m), and how far back they are kept
constexpr double kStep = 10.0;
constexpr double kKept = 15000.0;
/// So far back a gap's change is looked for (s)
constexpr double kTrend = 4.0;

int placeOf(double distance, double step) {
    return static_cast<int>(std::floor(distance / step));
}

} // namespace

void GapTimer::clear() {
    firstAt_.clear();
    inOrder_.clear();
}

void GapTimer::pass(double now, double distance) {
    const int place = placeOf(distance, step_);
    if (!firstAt_.try_emplace(place, now).second)
        return;
    inOrder_.push_back(place);
    if (inOrder_.size() > kMostPlaces) {
        firstAt_.erase(inOrder_.front());
        inOrder_.pop_front();
    }
}

double GapTimer::behindFirst(double now, double distance, double speed) const {
    const int place = placeOf(distance, step_);
    const auto first = firstAt_.find(place);
    if (first == firstAt_.end())
        return 0.0;
    return js::max(0.0, now - first->second - (distance - place * step_) / js::max(kSlowest, speed));
}

void SplitTimer::pass(std::size_t car, double now, double distance) {
    Passed& passed = cars_[car];
    if (!passed.seen) {
        passed = {.seen = true, .at = {}, .farthest = distance, .then = now, .last = now};
        return;
    }
    if (distance > passed.farthest) {
        for (int k = placeOf(passed.farthest, kStep) + 1; k <= placeOf(distance, kStep); k++)
            passed.at[k] = passed.last + (now - passed.last) *
                                             ((k * kStep - passed.farthest) / (distance - passed.farthest));
        passed.farthest = distance;
        passed.then = now;
        if (static_cast<double>(passed.at.size()) * kStep > kKept * 1.2)
            std::erase_if(passed.at, [oldest = placeOf(distance - kKept, kStep)](const auto& at) {
                return at.first < oldest;
            });
    }
    passed.last = now;
}

std::optional<double> SplitTimer::timeAt(std::size_t car, double distance) const {
    const Passed& passed = cars_[car];
    if (!passed.seen || distance > passed.farthest)
        return std::nullopt;
    const int k = placeOf(distance, kStep);
    const auto from = passed.at.find(k);
    const auto to = passed.at.find(k + 1);
    if (from == passed.at.end())
        return to == passed.at.end() ? std::nullopt : std::optional(to->second);
    if (to == passed.at.end()) {
        // It hasn't come to the next place yet
        const double part = (distance - k * kStep) / js::max(1e-6, passed.farthest - k * kStep);
        return from->second + (passed.then - from->second) * js::min(1.0, part);
    }
    return from->second + (to->second - from->second) * ((distance - k * kStep) / kStep);
}

std::optional<double> SplitTimer::gap(double now, std::size_t ahead, double distance) const {
    const std::optional<double> then = timeAt(ahead, distance);
    return then ? std::optional(js::max(0.0, now - *then)) : std::nullopt;
}

Splits PlayerSplits::look(const SplitTimer& timer, double now, std::span<const Racer> ordered) {
    const auto me = std::ranges::find_if(ordered, &Racer::player);
    if (me == ordered.end() || me->finishedAt)
        return {};
    // The one behind comes to where the other was; without a time for that, it is guessed from its speed
    const auto gap = [&timer, now](const Racer& ahead, const Racer& behind) {
        return timer.gap(now, ahead.car, behind.distance)
            .value_or((ahead.distance - behind.distance) / js::max(kSlowest, behind.speed));
    };
    Splits out;
    if (me != ordered.begin())
        out.ahead = {.car = (me - 1)->car, .gap = gap(*(me - 1), *me)};
    if (me + 1 != ordered.end() && !(me + 1)->finishedAt)
        out.behind = {.car = (me + 1)->car, .gap = gap(*me, *(me + 1))};

    history_.push_back({.now = now, .splits = out});
    while (history_.size() > 2 && history_[1].now < now - kTrend)
        history_.pop_front();
    const Then& then = history_.front();
    const auto grew = [&then, now](std::optional<Split>& split, const std::optional<Split>& was) {
        if (split && was && split->car == was->car && now - then.now > 1.0)
            split->grew = split->gap - was->gap;
    };
    grew(out.ahead, then.splits.ahead);
    grew(out.behind, then.splits.behind);
    return out;
}

} // namespace lcd
