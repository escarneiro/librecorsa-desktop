#include "sim/lap_recorder.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace lcd {

namespace {

/// Samples a second
constexpr double kSamplePeriod = 1.0 / 20.0;
/// A lap is seen from its start if its clock shows less (ms)
constexpr double kStartGrace = 250.0;
/// The longest that a corner reaches to each side of its apex (m)
constexpr double kCornerReach = 150.0;
/// Laps outside these aren't told of (ms)
constexpr double kShortest = 20000.0;
constexpr double kLongest = 900000.0;

double rounded(double x, double places) {
    if (!std::isfinite(x))
        return 0.0;
    return js::round(x * places) / places;
}

} // namespace

LapRecorder::LapRecorder(double length, std::span<const Turn> turns) : length_(length) {
    for (const Turn& turn : turns)
        corners_.push_back(
            {.turn = turn, .reach = js::min(kCornerReach, length / 2.0), .best = std::nullopt});
    std::ranges::stable_sort(corners_, {}, [](const Corner& corner) { return corner.turn.s; });
    const std::size_t n = corners_.size();
    if (n < 2)
        return;
    for (std::size_t i = 0; i < n; i++) {
        const double at = corners_[i].turn.s;
        const double nearest =
            js::min(between(at, corners_[(i + n - 1) % n].turn.s), between(at, corners_[(i + 1) % n].turn.s));
        corners_[i].reach = js::min(kCornerReach, nearest / 2.0);
    }
}

double LapRecorder::between(double a, double b) const {
    const double d = std::fmod(std::fmod(a - b, length_) + length_, length_);
    return js::min(d, length_ - d);
}

void LapRecorder::reset() {
    before_.reset();
    beginLap(false);
}

void LapRecorder::beginLap(bool seen) {
    seen_ = seen;
    valid_ = true;
    autopilot_ = false;
    samples_.clear();
}

void LapRecorder::collect(const Frame& frame) {
    if (!seen_)
        return;
    if (frame.autopilot)
        autopilot_ = true;
    if (!frame.times.counts)
        valid_ = false;
    const double t = frame.times.now / 1000.0;
    if (!std::isfinite(t) || (!samples_.empty() && t < samples_.back().t + kSamplePeriod - 1e-9))
        return;
    samples_.push_back({.t = t,
                        .s = rounded(frame.s, 10.0),
                        .speed = rounded(frame.speed, 10.0),
                        .throttle = rounded(frame.throttle, 100.0),
                        .brake = rounded(frame.brake, 100.0)});
}

std::optional<LapSummary> LapRecorder::update(const Frame& frame) {
    if (runId_ && *runId_ != frame.runId)
        reset();
    runId_ = frame.runId;
    const LapTimes& times = frame.times;
    const std::optional<Before> before =
        std::exchange(before_, Before{.lap = times.lap, .last = times.last, .now = times.now});
    const bool atStart = times.now < kStartGrace;
    if (!before) {
        if (atStart)
            beginLap(true);
        collect(frame);
        return std::nullopt;
    }
    const int step = times.lap - before->lap;
    if (step < 0 || step > 1) {
        beginLap(false);
        return std::nullopt;
    }
    if (step == 0) {
        // The first time over the line starts the clock again
        if (times.now < before->now)
            beginLap(atStart);
        collect(frame);
        return std::nullopt;
    }

    std::optional<LapSummary> done;
    // A lap too short to be one leaves the last time as it was. One that took as long as the last, to the
    // millisecond, is told apart by the clock just before the line
    if (seen_ && times.last && std::isfinite(*times.last) && *times.last > 0.0 &&
        (times.last != before->last || std::abs(*times.last - before->now) < kStartGrace))
        done = finishLap(frame, *times.last, before->lap);
    beginLap(true);
    collect(frame);
    return done;
}

std::optional<LapSummary> LapRecorder::finishLap(const Frame& frame, double time, int lap) {
    LapSummary out;
    out.lap = lap;
    out.time = js::round(time);
    if (out.time < kShortest || out.time > kLongest || samples_.empty())
        return std::nullopt;
    for (std::size_t i = 0; i < out.sectors.size(); i++) {
        out.sectors[i] = js::round(frame.times.sectors[i]);
        if (!std::isfinite(out.sectors[i]) || !(out.sectors[i] > 0.0))
            return std::nullopt;
    }
    if (frame.autopilot)
        autopilot_ = true;
    samples_.push_back({.t = 0.0,
                        .s = rounded(frame.s, 10.0),
                        .speed = rounded(frame.speed, 10.0),
                        .throttle = rounded(frame.throttle, 100.0),
                        .brake = rounded(frame.brake, 100.0)});

    // It may have ended while it was still open whether the car left the track
    out.valid = valid_ && frame.times.lastCounts;
    out.autopilot = autopilot_;
    out.touchedWall = !out.valid && wallLaps_.contains(lap);
    wallLaps_.erase(wallLaps_.begin(), wallLaps_.upper_bound(lap));
    const bool ranks = out.valid && !out.autopilot;

    if (best_)
        out.toBest = out.time - *best_;
    out.best = ranks && (!best_ || out.time < *best_);
    if (out.best)
        best_ = out.time;

    out.bestSectors = bestSectors_;
    if (ranks)
        for (std::size_t i = 0; i < out.sectors.size(); i++)
            if (!bestSectors_[i] || out.sectors[i] < *bestSectors_[i])
                bestSectors_[i] = out.sectors[i];
    if (bestSectors_[0] && bestSectors_[1] && bestSectors_[2])
        out.theoretical = *bestSectors_[0] + *bestSectors_[1] + *bestSectors_[2];

    double full = 0.0;
    double braking = 0.0;
    for (const Sample& sample : samples_) {
        out.topSpeed = js::max(out.topSpeed, sample.speed);
        full += sample.throttle > 0.98 ? 1.0 : 0.0;
        braking += sample.brake > 0.05 ? 1.0 : 0.0;
    }
    const auto n = static_cast<double>(samples_.size());
    out.fullThrottle = (full / n) * 100.0;
    out.braking = (braking / n) * 100.0;
    out.meanSpeed = (length_ / (out.time / 1000.0)) * 3.6;

    for (Corner& corner : corners_) {
        double lowest = std::numeric_limits<double>::infinity();
        for (const Sample& sample : samples_)
            if (between(sample.s, corner.turn.s) <= corner.reach)
                lowest = js::min(lowest, sample.speed);
        if (!std::isfinite(lowest))
            continue;
        out.corners.push_back(
            {.number = corner.turn.number, .name = corner.turn.name, .speed = lowest, .best = corner.best});
        if (ranks && (!corner.best || lowest > *corner.best))
            corner.best = lowest;
    }
    return out;
}

} // namespace lcd
