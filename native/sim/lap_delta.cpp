#include "sim/lap_delta.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

/// Distance resolution of the lap traces (m)
constexpr double kBucketM = 10.0;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// A Float64Array's length from a number (NaN is 0; one the web would refuse is taken as 0 too)
std::size_t traceLength(double trackLengthM) {
    const double n = std::ceil(trackLengthM / kBucketM) + 1.0;
    return std::isfinite(n) && n > 0.0 ? static_cast<std::size_t>(n) : 0;
}

} // namespace

LapDeltaTracker::LapDeltaTracker(double trackLengthM) : current_(traceLength(trackLengthM), kNaN) {}

void LapDeltaTracker::update(const LapSample& t) {
    std::vector<double>& cur = current_;
    // A new run (restart): the trace so far is not one lap any more, and the lap counter's jump is no completed lap.
    // The best lap stays the reference (same car, same session)
    if (runId_ && t.runId != *runId_)
        restartLap();
    runId_ = t.runId;
    if (!lap_)
        lap_ = t.lapCount;
    // (!== : a NaN count is never the same lap)
    if (!(t.lapCount == *lap_)) {
        // Lap completed: keep its trace when it is the new best and was recorded all the way round
        const std::optional<double> lap = t.lastLapTimeMs;
        const auto filled = static_cast<double>(std::count_if(cur.begin(), cur.end(), [](double v) { return !std::isnan(v); }));
        if (lap && t.bestLapTimeMs && *lap == *t.bestLapTimeMs && filled > static_cast<double>(cur.size()) * 0.9)
            best_ = cur;
        std::fill(cur.begin(), cur.end(), kNaN);
        lap_ = t.lapCount;
        lastBucket_ = -1.0;
    }
    const double b = std::floor(t.trackDistanceM / kBucketM);
    if (b < 0.0 || b >= static_cast<double>(cur.size()))
        return;
    // Fill the buckets passed since the last update (updates come every few metres at speed)
    const double from = lastBucket_ >= 0.0 && lastBucket_ < b ? lastBucket_ + 1.0 : b;
    for (double i = from; i <= b; i++) {
        double& v = cur[static_cast<std::size_t>(i)];
        if (std::isnan(v))
            v = t.currentLapTimeMs;
    }
    lastBucket_ = b;
}

std::optional<double> LapDeltaTracker::delta(double trackDistanceM, double currentLapTimeMs) const {
    const std::optional<double> ref = referenceTimeMs(trackDistanceM);
    if (!ref || currentLapTimeMs <= 0.0)
        return std::nullopt;
    return (currentLapTimeMs - *ref) / 1000.0;
}

std::optional<double> LapDeltaTracker::at(const std::vector<double>& trace, double i) {
    if (!(i >= 0.0 && i < static_cast<double>(trace.size())))
        return std::nullopt;
    return trace[static_cast<std::size_t>(i)];
}

std::optional<double> LapDeltaTracker::referenceTimeMs(double distM) const {
    if (!best_)
        return std::nullopt;
    const double f = distM / kBucketM;
    const double i = std::floor(f);
    const std::optional<double> a = at(*best_, i);
    if (!a || std::isnan(*a))
        return std::nullopt;
    const std::optional<double> b = at(*best_, i + 1.0);
    return !b || std::isnan(*b) ? *a : *a + (*b - *a) * (f - i);
}

std::optional<double> LapDeltaTracker::referenceGapS(double fromM, double toM, double lapLengthM) const {
    const std::optional<double> a = referenceTimeMs(fromM);
    const std::optional<double> b = referenceTimeMs(toM);
    if (!a || !b)
        return std::nullopt;
    const std::optional<double> lap = referenceTimeMs(lapLengthM - 1.0);
    double d = *b - *a;
    if (toM < fromM && lap)
        d += *lap;
    return d / 1000.0;
}

void LapDeltaTracker::reset() {
    best_.reset();
    restartLap();
}

void LapDeltaTracker::restartLap() {
    lap_.reset();
    lastBucket_ = -1.0;
    std::fill(current_.begin(), current_.end(), kNaN);
}

} // namespace lcd
