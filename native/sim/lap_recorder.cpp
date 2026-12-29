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

LapRecorder::LapRecorder(double length, std::span<const Turn> turns, Owner owner)
    : length_(length), owner_(std::move(owner)) {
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
    wallHit_ = false;
    sampledAt_.reset();
    conditions_.reset();
    devices_.clear();
    data_.clear();
}

void LapRecorder::addSample(const Frame& frame, double t) {
    const Vector3& p = frame.position;
    const Quaternion& q = frame.orientation;
    data_.insert(data_.end(),
                 {rounded(t, 1e3), rounded(frame.s, 10.0), rounded(p.x, 100.0), rounded(p.y, 100.0),
                  rounded(p.z, 100.0), rounded(q.x, 1e4), rounded(q.y, 1e4), rounded(q.z, 1e4),
                  rounded(q.w, 1e4), rounded(frame.speed, 10.0), rounded(frame.throttle, 100.0),
                  rounded(frame.brake, 100.0), rounded(frame.steering, 1e3), rounded(frame.gear, 1.0)});
}

void LapRecorder::noteConditions(const Frame& frame) {
    if (frame.autopilot)
        autopilot_ = true;
    if (!frame.conditions)
        return;
    const auto place = [](const auto& order, std::string_view name) {
        return std::ranges::find(order, name) - order.begin();
    };
    LapConditions next = *frame.conditions;
    next.input.clear();
    next.revision = lapRevision(owner_.vehicle);
    if (conditions_) {
        const LapConditions& before = *conditions_;
        if (place(kAssistOrder, before.assists) > place(kAssistOrder, next.assists))
            next.assists = before.assists;
        if (place(kRealismOrder, before.realism) < place(kRealismOrder, next.realism))
            next.realism = before.realism;
        next.wet = next.wet || before.wet;
        next.fixedSetup = next.fixedSetup && before.fixedSetup;
        // A moment when it isn't known leaves it as it was
        if (before.damage)
            next.damage = *before.damage && next.damage.value_or(true);
    }
    conditions_ = std::move(next);
}

void LapRecorder::collect(const Frame& frame) {
    if (!seen_)
        return;
    noteConditions(frame);
    if (!frame.input.empty()) {
        const auto known = std::ranges::find(devices_, frame.input, &std::pair<std::string, int>::first);
        if (known == devices_.end())
            devices_.emplace_back(frame.input, 1);
        else
            known->second++;
    }
    if (!frame.times.counts)
        valid_ = false;
    const double t = frame.times.now / 1000.0;
    if (!std::isfinite(t) || (sampledAt_ && t < *sampledAt_ + kSamplePeriod - 1e-9))
        return;
    addSample(frame, t);
    sampledAt_ = t;
}

std::optional<LapRecorder::Lap> LapRecorder::update(const Frame& frame) {
    if (runId_ && *runId_ != frame.runId)
        reset();
    runId_ = frame.runId;
    // Of the lap being driven, the one that ends now too. Fewer than before: the car was put somewhere
    if (frame.hardHits && hitsSeen_ && *frame.hardHits > *hitsSeen_ && seen_)
        wallHit_ = true;
    hitsSeen_ = frame.hardHits;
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

    std::optional<Lap> done;
    // A lap too short to be one leaves the last time as it was. One that took as long as the last, to the
    // millisecond, is told apart by the clock just before the line
    if (seen_ && times.last && std::isfinite(*times.last) && *times.last > 0.0 &&
        (times.last != before->last || std::abs(*times.last - before->now) < kStartGrace))
        done = finishLap(frame, *times.last, before->lap);
    beginLap(true);
    collect(frame);
    return done;
}

std::optional<LapRecorder::Lap> LapRecorder::finishLap(const Frame& frame, double time, int lap) {
    Lap lapDone;
    LapSummary& out = lapDone.summary;
    out.lap = lap;
    out.time = js::round(time);
    if (out.time < kShortest || out.time > kLongest || data_.empty())
        return std::nullopt;
    for (std::size_t i = 0; i < out.sectors.size(); i++) {
        out.sectors[i] = js::round(frame.times.sectors[i]);
        if (!std::isfinite(out.sectors[i]) || !(out.sectors[i] > 0.0))
            return std::nullopt;
    }
    noteConditions(frame);
    // The line was crossed `now` before this moment, and the place is the moment's
    addSample(frame, js::max(out.time / 1000.0 + js::max(0.0, frame.times.now) / 1000.0,
                             data_[data_.size() - kLapStride + kLapTime]));

    // It may have ended while it was still open whether the car left the track
    out.valid = valid_ && frame.times.lastCounts;
    out.autopilot = autopilot_;
    out.wallHit = wallHit_;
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
    const std::size_t samples = data_.size() / kLapStride;
    const auto at = [this](std::size_t i, LapField field) { return data_[i * kLapStride + field]; };
    for (std::size_t i = 0; i < samples; i++) {
        out.topSpeed = js::max(out.topSpeed, at(i, kLapSpeed));
        full += at(i, kLapThrottle) > 0.98 ? 1.0 : 0.0;
        braking += at(i, kLapBrake) > 0.05 ? 1.0 : 0.0;
    }
    const auto n = static_cast<double>(samples);
    out.fullThrottle = (full / n) * 100.0;
    out.braking = (braking / n) * 100.0;
    out.meanSpeed = (length_ / (out.time / 1000.0)) * 3.6;

    for (Corner& corner : corners_) {
        double lowest = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < samples; i++)
            if (between(at(i, kLapPlace), corner.turn.s) <= corner.reach)
                lowest = js::min(lowest, at(i, kLapSpeed));
        if (!std::isfinite(lowest))
            continue;
        out.corners.push_back(
            {.number = corner.turn.number, .name = corner.turn.name, .speed = lowest, .best = corner.best});
        if (ranks && (!corner.best || lowest > *corner.best))
            corner.best = lowest;
    }

    LapRecording& kept = lapDone.recording;
    kept.trackId = owner_.trackId;
    kept.vehicle = owner_.vehicle;
    kept.driverName = owner_.driverName;
    kept.driverCode = owner_.driverCode;
    kept.time = out.time;
    kept.sectors = out.sectors;
    kept.recordedAt = frame.clock;
    kept.sampleHz = 1.0 / kSamplePeriod;
    kept.data = std::move(data_);
    kept.mod = !owner_.modCar.empty() || owner_.trackId.starts_with("mod:");
    if (isLapModCar(owner_.modCar))
        kept.modCar = owner_.modCar;
    kept.wallHit = wallHit_;
    if (conditions_) {
        kept.conditions = conditions_;
        int most = 0;
        for (const auto& [device, moments] : devices_)
            if (moments > most) {
                most = moments;
                kept.conditions->input = device;
            }
    }
    if (!owner_.geometry.empty()) {
        kept.geometry = owner_.geometry;
        kept.trackLength = length_;
    }
    return lapDone;
}

} // namespace lcd
