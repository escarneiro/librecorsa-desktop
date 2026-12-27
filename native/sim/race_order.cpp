#include "sim/race_order.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

bool finished(const Racer& racer) {
    return racer.finishedAt && !racer.out;
}

bool before(const Racer& a, const Racer& b, double lap) {
    if (a.disqualified != b.disqualified)
        return b.disqualified;
    if (a.out != b.out)
        return b.out;
    if (finished(a) && finished(b)) {
        if (a.finishLaps != b.finishLaps)
            return a.finishLaps > b.finishLaps;
        if (*a.time() != *b.time())
            return *a.time() < *b.time();
        if (*a.finishedAt != *b.finishedAt)
            return *a.finishedAt < *b.finishedAt;
        return a.grid < b.grid;
    }
    if (finished(a) != finished(b)) {
        const Racer& done = finished(a) ? a : b;
        const Racer& runs = finished(a) ? b : a;
        // Past the line where the other's race ended, it is ahead
        const bool runnerAhead = runs.distance > done.finishLaps * lap;
        return runnerAhead != finished(a);
    }
    if (a.distance != b.distance)
        return a.distance > b.distance;
    return a.grid < b.grid;
}

} // namespace

void putInOrder(std::vector<Racer>& racers, double lap) {
    std::ranges::stable_sort(racers, [lap](const Racer& a, const Racer& b) { return before(a, b, lap); });
}

std::vector<RaceResult> classify(std::span<const Racer> ordered, double lap, int laps, bool closed) {
    std::vector<RaceResult> out;
    if (ordered.empty())
        return out;
    const Racer& winner = ordered.front();
    for (const Racer& racer : ordered) {
        const bool first = &racer == &winner;
        const bool done = finished(racer);
        RaceResult& result = out.emplace_back(RaceResult{.car = racer.car,
                                                         .player = racer.player,
                                                         .grid = racer.grid,
                                                         .best = racer.best,
                                                         .penalty = racer.penalty,
                                                         .disqualified = racer.disqualified});
        result.laps = done ? std::min(laps, racer.finishLaps)
                           : std::clamp(static_cast<int>(std::floor(racer.distance / lap)), 0, laps);
        if (finished(winner) && !first)
            result.lapsDown = std::max(
                0, done ? winner.finishLaps - result.laps
                        : static_cast<int>(std::floor((winner.finishLaps * lap - racer.distance) / lap)));
        if (done)
            result.time = racer.time();
        if (done && !first && result.lapsDown == 0 && winner.time())
            result.gap = *racer.time() - *winner.time();
        result.out = racer.out || racer.disqualified || (closed && !done);
        if (racer.why)
            result.why = racer.why;
        else if (racer.disqualified)
            result.why = OutReason::TrackLimits;
        else if (closed && !done)
            result.why = OutReason::TimeLimit;
        if (!result.out)
            result.why.reset();
    }
    return out;
}

bool resultClosed(std::span<const Racer> ordered, double now, double after) {
    if (ordered.empty() || !finished(ordered.front()))
        return false;
    return std::ranges::all_of(ordered, [](const Racer& racer) { return racer.finishedAt || racer.out; }) ||
           now - *ordered.front().finishedAt > after;
}

double timedResultCloses(std::optional<double> best) {
    return js::max(kResultCloses, 1.5 * (best.value_or(0.0) / 1000.0));
}

int lapsInTime(int minutes, double lap) {
    if (!(lap > 0.0) || !std::isfinite(lap))
        return 1;
    return static_cast<int>(
        std::clamp(std::floor(minutes * 60.0 / lap) + 1.0, 1.0, static_cast<double>(kMostTimedLaps)));
}

int lastLapAfter(int most) {
    return std::clamp(most + 1, 1, kMostTimedLaps);
}

} // namespace lcd
