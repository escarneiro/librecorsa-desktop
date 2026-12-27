#include "hud/hud_notices.hpp"

#include <cmath>

namespace lcd::hud {

namespace {

/// Back by more than this over a second (m)
constexpr double kBack = 2.0;
/// Slower is a car that stopped or is being turned round (km/h)
constexpr double kSlowest = 20.0;
constexpr double kWindowMs = 1000.0;
/// The wrong way for this long before the notice
constexpr double kNoticeMs = 2000.0;
constexpr double kSampleMs = 100.0;
/// Faster between two readings, the car was put there (m/s)
constexpr double kPlaced = 150.0;
/// This much the right way ends the notice (m)
constexpr double kForward = 0.5;

constexpr double kLowLaps = 1.5;
constexpr double kCriticalLaps = 0.5;
/// Of a lap: what is enough for the flag is no more than that over it
constexpr double kFinishMargin = 0.05;
constexpr double kFuelNoticeMs = 6000.0;
/// A lap that takes less burns none (kg)
constexpr double kLeastUse = 0.01;
/// The fuel going up by more is a refuel (kg)
constexpr double kRefuel = 0.5;
constexpr std::size_t kLaps = 3;

/// The short way round the lap
double shortWay(double d, double length) {
    if (!(length > 0.0))
        return d;
    double way = std::fmod(d, length);
    if (way > length / 2.0)
        way -= length;
    if (way <= -length / 2.0)
        way += length;
    return way;
}

} // namespace

bool goingWrongWay(std::optional<double> moved, bool onRoad, double speed) {
    return onRoad && moved && *moved < -kBack && speed > kSlowest / 3.6;
}

void WrongWayWatch::reset() {
    samples_.clear();
    wrongSince_.reset();
    shown_ = false;
}

bool WrongWayWatch::update(const Frame& f) {
    if (runId_ != f.runId) {
        runId_ = f.runId;
        reset();
    }
    if (!f.active || !std::isfinite(f.s) || !std::isfinite(f.nowMs)) {
        reset();
        return false;
    }
    if (!samples_.empty()) {
        const Sample last = samples_.back();
        const double passed = f.nowMs - last.t;
        if (passed < 0.0 || passed > kWindowMs) {
            // A pause: nothing to compare across it
            reset();
        } else if (passed < kSampleMs) {
            return shown_;
        } else {
            const double step = shortWay(f.s - last.s, f.lapLength);
            if (std::abs(step) > (kPlaced * passed) / 1000.0 + 5.0 || step > kForward)
                reset();
        }
    }
    samples_.push_back({f.nowMs, f.s});
    // Back to the newest reading at least a second old
    while (samples_.size() > 1 && f.nowMs - samples_[1].t >= kWindowMs)
        samples_.pop_front();
    const Sample& before = samples_.front();
    std::optional<double> moved;
    if (f.nowMs - before.t >= kWindowMs)
        moved = shortWay(f.s - before.s, f.lapLength);
    if (goingWrongWay(moved, f.onRoad, std::abs(f.speed))) {
        if (!wrongSince_)
            wrongSince_ = f.nowMs;
        shown_ = f.nowMs - *wrongSince_ >= kNoticeMs;
    } else {
        wrongSince_.reset();
        shown_ = false;
    }
    return shown_;
}

void FuelUse::update(std::uint64_t runId, int lap, double fuel) {
    if (runId_ != runId || fuel > fuel_ + kRefuel) {
        runId_ = runId;
        lap_ = lap;
        fuel_ = fuel;
        atLine_.reset();
        used_.clear();
        return;
    }
    fuel_ = fuel;
    if (lap == lap_)
        return;
    if (atLine_ && lap == lap_ + 1) {
        const double used = *atLine_ - fuel;
        if (used > kLeastUse) {
            used_.push_back(used);
            if (used_.size() > kLaps)
                used_.erase(used_.begin());
        }
    }
    atLine_ = fuel;
    lap_ = lap;
}

std::optional<double> FuelUse::perLap() const {
    if (used_.empty() || !(fuel_ > 0.0))
        return std::nullopt;
    double sum = 0.0;
    for (const double used : used_)
        sum += used;
    return sum / static_cast<double>(used_.size());
}

std::optional<double> fuelLaps(double fuel, std::optional<double> perLap) {
    if (!perLap || !(*perLap > kLeastUse) || !(fuel >= 0.0))
        return std::nullopt;
    return fuel / *perLap;
}

std::optional<LowFuel> lowFuelLevel(std::optional<double> lapsLeft, std::optional<double> toGo) {
    if (!lapsLeft || *lapsLeft >= kLowLaps || (toGo && *lapsLeft >= *toGo + kFinishMargin))
        return std::nullopt;
    return *lapsLeft < kCriticalLaps ? LowFuel::Critical : LowFuel::Low;
}

void LowFuelWatch::reset() {
    called_ = 0;
    notice_.reset();
}

std::optional<LowFuelWatch::Notice> LowFuelWatch::update(double nowMs, double fuel,
                                                         std::optional<double> perLap, std::uint64_t runId,
                                                         std::optional<double> toGo, bool active) {
    if (runId_ != runId) {
        runId_ = runId;
        reset();
    }
    if (!active)
        return std::nullopt;
    const std::optional<double> lapsLeft = fuelLaps(fuel, perLap);
    const std::optional<LowFuel> level = lowFuelLevel(lapsLeft, toGo);
    const int rank = level ? static_cast<int>(*level) : 0;
    if (rank < called_) {
        // More fuel again: this one may be called again
        called_ = rank;
        if (notice_ && static_cast<int>(notice_->level) > rank)
            notice_.reset();
    } else if (level && rank > called_) {
        called_ = rank;
        notice_ = Notice{*level, *lapsLeft};
        since_ = nowMs;
    }
    if (!notice_)
        return std::nullopt;
    const double age = nowMs - since_;
    if (age < 0.0 || age >= kFuelNoticeMs)
        notice_.reset();
    return notice_;
}

} // namespace lcd::hud
