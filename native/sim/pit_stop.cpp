#include "sim/pit_stop.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

constexpr double kLimitKmhDefault = 60.0;
/// Over the limit by more than this (km/h), for this long (s), is speeding
constexpr double kSpeedingMargin = 3.0;
constexpr double kSpeedingSeconds = 0.4;
/// Slower than this the car stands (km/h)
constexpr double kStands = 3.5;
/// In the box within this, along the lane and across it (m)
constexpr double kBoxAlong = 2.6;
constexpr double kBoxAcross = 2.0;
/// The way in shows from this far before the lane leaves the road (m)
constexpr double kApproach = 600.0;
/// How long the green light out shows (s)
constexpr double kReleaseSeconds = 2.5;
/// Less damage than this isn't repaired
constexpr double kScratch = 0.03;

double tenths(double value) {
    return js::round(value * 10.0) / 10.0;
}

} // namespace

double tyreChangeSeconds(const std::function<double()>& chance) {
    const double kind = chance();
    const double base = kind < 0.75 ? 2.2 : kind < 0.95 ? 3.0 : 4.0;
    const double spread = kind < 0.75 ? 0.8 : kind < 0.95 ? 1.0 : 1.2;
    return tenths(base + chance() * spread);
}

double repairSeconds(double damage, int punctures) {
    if (damage < kScratch && punctures == 0)
        return 0.0;
    return tenths(js::min(14.0, 1.5 + damage * 9.0 + punctures * 1.5));
}

std::size_t playersBox(const PitLane& lane) {
    return lane.boxes.size() / 2;
}

bool pitBoxShown(const PitReading& pit) {
    return pit.orders.boxing || pit.phase != PitPhase::Track || repairSeconds(pit.damage, 0) > 0.0;
}

bool pitGuideShown(const PitReading& pit) {
    return pit.orders.boxing && pit.phase != PitPhase::Servicing && pit.phase != PitPhase::Released;
}

PitStops::PitStops(const PitLane* lane, CompoundSlot compound, std::function<double()> chance)
    : lane_(lane), chance_(std::move(chance)), orders_{.compound = compound} {
    used_.start(compound);
    if (lane_ != nullptr)
        box_ = playersBox(*lane_);
}

const PitBox* PitStops::box() const {
    if (lane_ == nullptr || lane_->boxes.empty())
        return nullptr;
    return &lane_->boxes[std::min(box_, lane_->boxes.size() - 1)];
}

void PitStops::toggleLimiter() {
    if (!zoneLimiter_)
        ownLimiter_ = !ownLimiter_;
}

void PitStops::towing(double left, double total) {
    tow_ = {js::max(0.0, left), js::max(0.0, total)};
}

void PitStops::endTow() {
    if (!std::exchange(tow_, std::nullopt))
        return;
    left_ = 0.0;
    if (wasInLane_) {
        phase_ = PitPhase::Released;
        releaseLeft_ = kReleaseSeconds;
        // The crew doesn't start on it as it stands there
        servedThisVisit_ = true;
    } else {
        phase_ = PitPhase::Track;
    }
}

void PitStops::goBack() {
    tow_.reset();
    phase_ = PitPhase::Track;
    left_ = releaseLeft_ = 0.0;
}

void PitStops::reset(CompoundSlot compound) {
    PitStops fresh(lane_, compound, std::move(chance_));
    fresh.orders_.repair = orders_.repair;
    *this = std::move(fresh);
}

void PitStops::inRace(const std::optional<Asked>& asked) {
    asked_ = asked;
    if (lane_ != nullptr)
        box_ = asked_ ? asked_->box : playersBox(*lane_);
    if (asked_)
        used_.add(asked_->tyres);
}

PitStops::Step PitStops::update(const Frame& f) {
    const double kmh = js::max(0.0, f.speed * 3.6);
    const std::optional<PitSpot> spot = lane_ != nullptr ? f.spot : std::nullopt;
    Step out;
    releaseLeft_ = js::max(0.0, releaseLeft_ - f.seconds);

    if (tow_) {
        // The crew's clock is the tow's. No stop starts, and nothing is called
        wasInLane_ = wasInLane_ || spot.has_value();
        zoneLimiter_ = spot && spot->limited;
        overSeconds_ = 0.0;
        phase_ = spot ? PitPhase::Servicing : PitPhase::Track;
        left_ = tow_->left;
        total_ = tow_->total;
        repair_ = tow_->total;
        out.reading = reading(f, spot.has_value());
        return out;
    }
    if (!spot) {
        if (std::exchange(wasInLane_, false)) {
            calledThisVisit_ = false;
            servedThisVisit_ = false;
            ownLimiter_ = false;
        }
        zoneLimiter_ = false;
        overSeconds_ = 0.0;
        phase_ = lane_ != nullptr && orders_.boxing && lane_->besideLap(f.s, kApproach) ? PitPhase::Approach
                                                                                       : PitPhase::Track;
        out.reading = reading(f, false);
        return out;
    }

    wasInLane_ = true;
    zoneLimiter_ = spot->limited;
    // One switched on before the limit starts goes off with it
    if (spot->limited)
        ownLimiter_ = false;
    overSeconds_ = spot->limited && kmh > lane_->limitKmh + kSpeedingMargin ? overSeconds_ + f.seconds : 0.0;
    if (overSeconds_ >= kSpeedingSeconds && !calledThisVisit_) {
        calledThisVisit_ = true;
        calls_++;
        out.speeding = true;
    }

    const PitBox* const mine = box();
    if (phase_ == PitPhase::Servicing) {
        left_ = js::max(0.0, left_ - f.seconds);
        if (left_ <= 0.0) {
            out.served = orders_;
            out.served->repair = orders_.repair && repair_ > 0.0;
            phase_ = PitPhase::Released;
            releaseLeft_ = kReleaseSeconds;
            servedThisVisit_ = true;
            orders_.boxing = false;
            stops_++;
            used_.add(orders_.compound);
        }
    } else if (mine != nullptr && !servedThisVisit_) {
        const bool inBox = std::abs(spot->laneM - mine->laneM) <= kBoxAlong &&
                           std::abs(spot->offset - mine->offset) <= kBoxAcross;
        if (inBox && kmh <= kStands) {
            const double tyres = tyreChangeSeconds(chance_);
            repair_ = orders_.repair ? repairSeconds(f.damage, f.punctures) : 0.0;
            // Both at the same time
            total_ = js::max(tyres, repair_);
            left_ = total_;
            phase_ = PitPhase::Servicing;
        } else {
            phase_ = inBox ? PitPhase::Box : PitPhase::Lane;
        }
    } else {
        phase_ = releaseLeft_ > 0.0 ? PitPhase::Released : PitPhase::Lane;
    }
    out.reading = reading(f, true);
    return out;
}

void PitStops::hold(PlayerInput& input, double speed) const {
    if (holdsCar()) {
        input.throttle = 0.0;
        input.brake = 1.0;
        input.steer.reset();
        input.stick.reset();
        input.keys = 0.0;
        input.shiftUp = false;
        input.shiftDown = false;
        return;
    }
    if (const std::optional<double> limit = limiter()) {
        const LimitedPedals held = limitedPedals(speed, *limit, input.throttle, input.brake);
        input.throttle = held.throttle;
        input.brake = held.brake;
    }
}

std::optional<double> PitStops::limiter() const {
    if (!limiterOn())
        return formation && formation->assisted ? std::optional(formation->pace) : std::nullopt;
    const double limit = (lane_ != nullptr ? lane_->limitKmh : kLimitKmhDefault) / 3.6;
    return formation ? js::min(limit, formation->pace) : limit;
}

PitReading PitStops::reading(const Frame& f, bool inLane) const {
    PitReading out;
    const double kmh = js::max(0.0, f.speed * 3.6);
    const PitBox* const mine = box();
    out.phase = phase_;
    out.limiter = limiterOn();
    out.limitKmh = lane_ != nullptr ? lane_->limitKmh : kLimitKmhDefault;
    out.overLimit = kmh > out.limitKmh + 0.6;
    out.speedingCalls = calls_;
    if (inLane && mine != nullptr && !servedThisVisit_ && phase_ != PitPhase::Servicing)
        out.toBox = tenths(mine->laneM - f.spot->laneM);
    if (phase_ == PitPhase::Approach) {
        out.toEntry = js::max(0.0, js::round(lane_->toEntry(f.s)));
        out.entryOnRight = lane_->entrySide > 0;
    }
    out.box = mine != nullptr ? mine->index : 0;
    out.left = tenths(left_);
    out.total = total_;
    out.repair = phase_ == PitPhase::Servicing ? repair_ : orders_.repair ? repairSeconds(f.damage, f.punctures) : 0.0;
    out.damage = f.damage;
    out.orders = orders_;
    out.stops = stops_;
    if (asked_) {
        out.required = asked_->required;
        if (asked_->twoCompounds)
            out.twoCompounds = used_.satisfied();
    }
    return out;
}

} // namespace lcd
