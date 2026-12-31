#include "sim/tyre_calls.hpp"

#include "core/jsmath.hpp"
#include "sim/dice.hpp"

#include <cmath>

namespace lcd {

namespace {

// Water on the line (mm)
constexpr double kInterOn = 0.2;
constexpr double kInterOff = 0.13;
constexpr double kWetOn = 1.15;
constexpr double kWetOff = 0.8;
constexpr double kNerveSpread = 0.12;
/// A call stands so long before the leader comes in, and each place after it later (s), with a spread of its own
constexpr double kConfirm = 6.0;
constexpr double kStagger = 3.0;
constexpr double kJitter = 2.0;
/// Between two cars into the lane (s), and for one that was turned away before
constexpr double kEntryGap = 3.0;
constexpr double kLeastEntryGap = 0.6;
/// It was so long ago (s): not in this same pass
constexpr double kTurnedAwayBefore = 10.0;
/// None so soon after another stop (laps, s), nor so near the end (laps)
constexpr double kLeastStintLaps = 2.0;
constexpr double kLeastStint = 150.0;
constexpr int kLeastLapsLeft = 2;

CompoundSlot tyresOf(TyreKind kind, CompoundSlot slick) {
    return kind == TyreKind::Intermediate ? CompoundSlot::Intermediate
           : kind == TyreKind::Wet        ? CompoundSlot::Wet
                                          : slick;
}

} // namespace

TyreKind kindOf(CompoundSlot tyres) {
    return tyres == CompoundSlot::Intermediate ? TyreKind::Intermediate
           : tyres == CompoundSlot::Wet        ? TyreKind::Wet
                                               : TyreKind::Slick;
}

TyreThresholds TyreThresholds::of(double nerve) {
    const double k = 1.0 + kNerveSpread * clamp(std::isfinite(nerve) ? nerve : 0.0, -1.0, 1.0);
    return {kInterOn * k, kInterOff * k, kWetOn * k, kWetOff * k};
}

TyreKind kindFor(double lineWater, TyreKind from, const TyreThresholds& by) {
    const double w = lineWater > 0.0 ? lineWater : 0.0;
    if (from == TyreKind::Slick)
        return w > by.wetOn ? TyreKind::Wet : w > by.interOn ? TyreKind::Intermediate : TyreKind::Slick;
    if (from == TyreKind::Intermediate)
        return w > by.wetOn ? TyreKind::Wet : w < by.interOff ? TyreKind::Slick : TyreKind::Intermediate;
    return w < by.interOff ? TyreKind::Slick : w < by.wetOff ? TyreKind::Intermediate : TyreKind::Wet;
}

void TyreCalls::reset(std::uint32_t seed) {
    seed_ = seed;
    drivers_.clear();
    lastEntry_ = kNever;
    waiting_.clear();
}

TyreCalls::Driver& TyreCalls::driver(std::string_view code, CompoundSlot tyres) {
    if (const auto found = drivers_.find(code); found != drivers_.end())
        return found->second;
    Dice dice(seed_ ^ seedOf(code) ^ 0x2f6b9d13U);
    Driver out;
    out.by = TyreThresholds::of(dice() * 2.0 - 1.0);
    out.jitter = dice();
    out.slick = kindOf(tyres) == TyreKind::Slick ? tyres : CompoundSlot::Medium;
    return drivers_.emplace(code, out).first->second;
}

TyreCalls::Call TyreCalls::update(double now, double lineWater, const Car& car) {
    Driver& d = driver(car.code, car.tyres);
    const TyreKind fitted = kindOf(car.tyres);
    if (fitted == TyreKind::Slick)
        d.slick = car.tyres;
    // At first on what it has: a race starts on the right ones
    if (!d.kind) {
        d.kind = fitted;
        d.since = now;
    }
    if (const TyreKind next = kindFor(lineWater, *d.kind, d.by); next != *d.kind) {
        d.kind = next;
        d.since = now;
    }
    const bool change = *d.kind != fitted;
    const double wait = kConfirm + static_cast<double>(car.rank) * kStagger + clamp(d.jitter, 0.0, 1.0) * kJitter;
    const bool due = change && car.racing && car.lapsLeft >= kLeastLapsLeft && now - d.since >= wait &&
                     (car.lapsDone - d.stopLaps >= kLeastStintLaps || now - d.stopAt >= kLeastStint);
    return {tyresOf(*d.kind, d.slick), change, due};
}

std::optional<CompoundSlot> TyreCalls::forStop(std::string_view code, CompoundSlot tyres) const {
    const auto found = drivers_.find(code);
    if (found == drivers_.end() || !found->second.kind || *found->second.kind == kindOf(tyres))
        return std::nullopt;
    return tyresOf(*found->second.kind, found->second.slick);
}

void TyreCalls::stopped(std::string_view code, double now, int lapsDone, CompoundSlot tyres) {
    Driver& d = driver(code, tyres);
    d.stopAt = now;
    d.stopLaps = lapsDone;
    // A call for others starts to wait anew
    if (d.kind != kindOf(tyres)) {
        d.kind = kindOf(tyres);
        d.since = now;
    }
    if (kindOf(tyres) == TyreKind::Slick)
        d.slick = tyres;
}

bool TyreCalls::mayEnter(std::string_view code, double now, bool lastChance) const {
    const auto turned = waiting_.find(code);
    const bool waited = turned != waiting_.end() && now - turned->second > kTurnedAwayBefore;
    return lastChance || !(now - lastEntry_ < (waited ? kLeastEntryGap : kEntryGap));
}

void TyreCalls::turnedAway(std::string_view code, double now) {
    waiting_.try_emplace(std::string(code), now);
}

void TyreCalls::entered(std::string_view code, double now) {
    lastEntry_ = now;
    if (const auto found = waiting_.find(code); found != waiting_.end())
        waiting_.erase(found);
}

void TyreCalls::goBack(double now) {
    if (lastEntry_ > now)
        lastEntry_ = kNever;
    for (auto& [code, driver] : drivers_) {
        if (driver.stopAt > now)
            driver.stopAt = driver.stopLaps = kNever;
        driver.since = js::min(driver.since, now);
    }
    std::erase_if(waiting_, [now](const auto& turned) { return turned.second > now; });
}

} // namespace lcd
