#include "sim/car_recovery.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// Slower than this the car stands, and faster than this it is free (km/h)
constexpr double kStands = 3.0;
constexpr double kFree = 5.0;
/// Trying for this long without moving is being stuck (s), forgotten this long after giving up
constexpr double kStuckAfter = 4.0;
constexpr double kForgets = 2.0;
/// The way out is offered after standing for this long, stalled for this long, or off the road for this long (s)
constexpr double kStandingOffer = 0.5;
constexpr double kStalledOffer = 6.0;
constexpr double kOffRoadOffer = 10.0;
/// Of the pedals: trying to drive off, and holding the car
constexpr double kTries = 0.3;
constexpr double kHolds = 0.1;
constexpr double kClutchHolds = 0.5;

constexpr double kHoldSeconds = 1.0;
/// Before the crew's repairs (s)
constexpr double kTowSeconds = 20.0;

double passed(double seconds) {
    return std::isfinite(seconds) && seconds > 0.0 ? seconds : 0.0;
}

} // namespace

std::optional<ImmobileWatch::Found> ImmobileWatch::update(const Frame& f) {
    if (!f.watched) {
        reset();
        return std::nullopt;
    }
    const double h = passed(f.seconds);
    const double speed = std::abs(f.kmh);
    const bool stands = speed < kStands;
    stopped_ = stands ? stopped_ + h : 0.0;
    stalled_ = f.stalled ? stalled_ + h : 0.0;
    if (stands && f.offTrack)
        offRoad_ += h;
    else if (speed >= kFree || !f.offTrack)
        offRoad_ = 0.0;

    if (speed >= kFree) {
        stuck_ = false;
        trying_ = idle_ = 0.0;
    } else if (!stuck_) {
        const bool tries = stands && f.throttle >= kTries && f.brake < kHolds && f.handbrake < kHolds &&
                           f.clutch < kClutchHolds && f.gear != 0 && !f.stalled;
        if (tries) {
            trying_ += h;
            idle_ = 0.0;
            stuck_ = trying_ >= kStuckAfter;
        } else {
            // A breath between two tries keeps the count
            idle_ += h;
            if (!stands || idle_ >= kForgets)
                trying_ = 0.0;
        }
    }

    // One that is spared an empty tank goes on
    if (f.ranDry && stopped_ >= kStandingOffer)
        return Found{Immobile::NoFuel, true};
    if (f.stalled)
        return Found{Immobile::Stalled, stopped_ >= kStandingOffer && stalled_ >= kStalledOffer};
    if (stuck_)
        return Found{Immobile::Stuck, true};
    if (offRoad_ >= kOffRoadOffer)
        return Found{Immobile::OffRoad, true};
    return std::nullopt;
}

double towSeconds(double repair) {
    return js::round((kTowSeconds + passed(repair)) * 10.0) / 10.0;
}

Tow::Step Tow::update(const Frame& f) {
    const double h = passed(f.seconds);
    if (total_) {
        held_ = 0.0;
        armed_ = false;
        left_ = js::max(0.0, left_ - h);
        if (left_ > 0.0)
            return {};
        total_.reset();
        return {.done = true};
    }
    if (!f.offered) {
        held_ = 0.0;
        armed_ = false;
        return {};
    }
    if (!f.held) {
        armed_ = true;
        held_ = 0.0;
    } else if (armed_) {
        held_ += h;
    }
    if (f.asked || held_ >= kHoldSeconds) {
        held_ = 0.0;
        armed_ = false;
        total_ = std::isfinite(f.takes) ? js::max(0.0, f.takes) : kTowSeconds;
        left_ = *total_;
        return {.started = true, .hold = 1.0};
    }
    return {.hold = js::min(1.0, held_ / kHoldSeconds)};
}

} // namespace lcd
