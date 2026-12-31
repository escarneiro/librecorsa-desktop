#include "sim/lap_timer.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// A car that moves more than this at once has jumped (m)
constexpr double kJump = 100.0;
/// After this long elsewhere it was a cut (s)
constexpr double kSettles = 1.0;
/// At this mean speed a lap would be too quick (m/s)
constexpr double kTooFast = 90.0;

bool isJump(double moved) {
    return std::abs(moved) > kJump;
}

} // namespace

void CutWatch::reset() {
    pending_ = 0.0;
    since_ = 0.0;
}

bool CutWatch::update(double moved, double seconds) {
    if (isJump(moved)) {
        pending_ += moved;
        since_ = 0.0;
        if (!isJump(pending_))
            pending_ = 0.0;
        return false;
    }
    if (pending_ == 0.0)
        return false;
    since_ += seconds;
    return since_ >= kSettles && settle();
}

bool CutWatch::settle() {
    const bool cut = pending_ > kJump;
    reset();
    return cut;
}

void LapTimer::start(double s, bool race) {
    const double length = track_.length();
    const bool hillClimb = track_.data().pointToPoint.has_value();
    running_ = false;
    restingAtStart_ = hillClimb && s >= length - 10.0;
    time_ = 0.0;
    lapStart_ = 0.0;
    sectorStart_ = 0.0;
    const bool pastLine = !hillClimb && s > 0.0 && s < length * 0.5;
    shortStart_ = race && pastLine;
    lineStarts_ = !shortStart_;
    times_.counts = true;
    times_.outLap = lineStarts_;
    times_.now = 0.0;
    times_.topSpeed = 0.0;
    if (race) {
        times_.last.reset();
        times_.lastCounts = true;
        times_.best.reset();
        times_.sectors = {};
        times_.bestSectors = {};
    }
}

void LapTimer::moved() {
    lineStarts_ = false;
    shortStart_ = false;
    restingAtStart_ = false;
    times_.counts = false;
}

void LapTimer::putBack() {
    shortStart_ = false;
    restingAtStart_ = false;
    times_.counts = false;
}

void LapTimer::goBack(std::optional<int> lap, std::optional<bool> outLap) {
    putBack();
    lineStarts_ = outLap.value_or(lineStarts_);
    times_.outLap = lineStarts_;
    times_.lap = std::max(0, lap.value_or(times_.lap));
}

void LapTimer::standAt(double s) {
    lastS_ = s;
    cuts_.reset();
    lastSector_ = track_.sampleAt(s).sector;
}

void LapTimer::update(double s, double speed, double seconds) {
    const double length = track_.length();
    const int sector = track_.sampleAt(s).sector;
    const double moved = wrapHalf(s - lastS_, length);
    if (cuts_.update(moved, seconds))
        times_.counts = false;
    if (sector != lastSector_) {
        if (!isJump(moved) && sector == lastSector_ + 1)
            finishSector(lastSector_);
        lastSector_ = sector;
    }

    const bool overLine = lastS_ > length * 0.85 && s < length * 0.15;
    const auto startClock = [&] {
        lineStarts_ = false;
        lapStart_ = time_;
        sectorStart_ = time_;
    };
    if (const std::optional<PointToPoint>& climb = track_.data().pointToPoint) {
        if (overLine) {
            cuts_.reset();
            startClock();
            running_ = true;
            // Only from a standing start
            times_.counts = restingAtStart_;
            restingAtStart_ = false;
        } else if (running_ && lastS_ < climb->finishS && s >= climb->finishS && s - lastS_ < 50.0) {
            if (cuts_.settle())
                times_.counts = false;
            running_ = false;
            finishLap(speed);
        } else if (s >= length - 10.0) {
            if (std::abs(speed) < 0.5)
                restingAtStart_ = true;
        } else {
            restingAtStart_ = false;
        }
    } else if (overLine) {
        const bool cut = cuts_.settle();
        if (lineStarts_) {
            startClock();
        } else {
            if (cut)
                times_.counts = false;
            finishLap(speed);
        }
    }
    lastS_ = s;
}

void LapTimer::look(double speed, bool offTrack) {
    const double kmh = js::max(0.0, speed * 3.6);
    times_.topSpeed = js::max(times_.topSpeed, kmh);
    times_.topSpeedEver = js::max(times_.topSpeedEver, kmh);
    if (offTrack)
        times_.counts = false;
    times_.outLap = lineStarts_;
    times_.now = js::max(0.0, time_ - lapStart_);
}

void LapTimer::finishSector(int sector) {
    const double took = time_ - sectorStart_;
    sectorStart_ = time_;
    if (!(took > js::min(8000.0, shortestLap() / 5.0)))
        return;
    const auto i = static_cast<std::size_t>(sector - 1);
    times_.sectors[i] = took;
    std::optional<double>& best = times_.bestSectors[i];
    if (!(sector == 1 && shortStart_) && times_.counts && (!best || took < *best))
        best = took;
}

void LapTimer::finishLap(double speed) {
    const double took = time_ - lapStart_;
    const bool counts = !shortStart_ && times_.counts && !undecided_;
    shortStart_ = false;
    finishSector(3);
    lapStart_ = time_;
    if (took > shortestLap()) {
        times_.last = took;
        if (counts && (!times_.best || took < *times_.best))
            times_.best = took;
    }
    times_.lastCounts = counts;
    times_.lap++;
    times_.topSpeed = speed * 3.6;
    times_.counts = true;
}

double LapTimer::shortestLap() const {
    const std::optional<PointToPoint>& climb = track_.data().pointToPoint;
    return js::min(45'000.0, ((climb ? climb->finishS : track_.length()) / kTooFast) * 1000.0);
}

} // namespace lcd
