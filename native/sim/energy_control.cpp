#include "sim/energy_control.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

namespace lcd {

namespace {

using Limits = EnergyLimits;

// km/h
constexpr double kStartsAt = 50.0;
constexpr double kSlow = 210.0;
constexpr double kChargesFrom = 245.0;
/// Below this the rest may drop at once (W)
constexpr double kFree = 100'000.0;
constexpr double kBoostInRace = 150'000.0;
/// The first drop stands for so long (s)
constexpr double kHold = 1.0;
// How fast charging flat out begins, and a boost comes back (W/s)
constexpr double kChargeRate = 540'000.0;
constexpr double kBoostRate = 2'000'000.0;
// Of the throttle
constexpr double kFlatOut = 0.95;
constexpr double kAllOfIt = 0.98;
/// With `kAllOfIt` for so long the weaker stretches count (s)
constexpr double kPending = 1.0;
/// s/MJ: charges in any case
constexpr double kAlways = 1e6;

} // namespace

double mostDriveAt(double speed, bool overtakes, bool slow, bool weaker) {
    const double v = js::max(0.0, speed);
    double kw = 0.0;
    if (slow) {
        if (overtakes)
            kw = v >= 310.0 ? 0.0 : v >= 300.0 ? 4650.0 - 15.0 * v : 750.0 - 2.0 * v;
        else
            kw = v >= 300.0 ? 0.0 : 1050.0 - 3.5 * v;
    } else if (overtakes) {
        kw = v >= 355.0 ? 0.0 : 7100.0 - 20.0 * v;
    } else if (v >= 345.0) {
        kw = 0.0;
    } else if (v >= 340.0) {
        kw = 6900.0 - 20.0 * v;
    } else {
        kw = weaker && v < 310.0 ? 250.0 : 1800.0 - 5.0 * v;
    }
    return js::max(0.0, js::min(Limits::kMost, kw * 1000.0));
}

double lastingDrive(double energy, double dropRate) {
    if (energy <= Limits::kSpare)
        return 0.0;
    return js::min(Limits::kMost, std::sqrt(kFree * kFree + 2.0 * dropRate * (energy - Limits::kSpare)));
}

double worthOfEnergy(double speed, double untilBraking, double mass) {
    if (!std::isfinite(untilBraking))
        return std::numeric_limits<double>::infinity();
    const double v = js::max(5.0, speed);
    return (1e6 * js::max(0.0, untilBraking)) / (mass * v * v * v);
}

void EnergyControl::release() {
    const EnergyControl before = *this;
    *this = {};
    level = before.level;
    starts = before.starts;
    last = before.last;
    boostHeld = before.boostHeld;
}

double EnergyControl::step(const Now& now) {
    if (starts && now.speed >= kStartsAt)
        starts = false;
    const double share = js::max(0.0, now.share);
    const bool flat = now.throttle >= kFlatOut;
    const bool before = wasFlatOut;
    wasFlatOut = flat;
    flatOut = now.throttle >= kAllOfIt ? flatOut + now.time : 0.0;
    const bool weaker = now.weaker && flatOut >= kPending;
    double most = mostDriveAt(now.speed, now.overtakes, now.slow, weaker);
    if (now.overtakes && now.overtakeShare < 1.0) {
        const double usual = mostDriveAt(now.speed, false, now.slow, weaker);
        most = usual + js::max(0.0, now.overtakeShare) * (most - usual);
    }
    const bool managed = !std::isnan(now.driveAbove);
    const bool saves = managed && !(now.worth > now.driveAbove);
    if (now.boosts && !boostHeld)
        boostFrom = js::max(0.0, last);
    else if (now.boosts && !saves && !limited)
        boostFrom = js::max(boostFrom, js::max(0.0, last));
    boostHeld = now.boosts;
    const bool raises = boostHeld && !now.boostHolds;
    const bool keeps = boostHeld && now.boostHolds;

    const bool slow = now.speed < kSlow;
    if (!flat)
        chargesNoMore = false;
    const double lasting = starts ? 0.0 : lastingDrive(now.charge * Limits::kStore, now.dropRate);
    double wanted = Limits::kMost * share;
    if (saves && !raises)
        wanted = 0.0;
    else if (raises && saves && now.boostCapped)
        wanted = js::min(wanted, js::max(boostFrom, kBoostInRace));
    wanted = js::min(wanted, lasting);
    const bool helps = wanted > 0.0;

    /// On towards what is wanted, and below `kFree` all the way at once
    const auto drop = [&](double from, double by) {
        level = js::max(wanted, from - by);
        if (level < kFree)
            level = wanted;
        limited = true;
        holds = 0.0;
    };
    const auto given = [&] { return js::min(level, js::max(0.0, last)); };
    /// A boost that only holds still can
    const bool kept = keeps && level <= lasting + 1.0;
    const bool bigDrop = now.mostDrop > Limits::kDrop;
    if (!flat || slow || now.returns) {
        if (slow && flat && charges)
            chargesNoMore = true;
        if (now.returns)
            chargesNoMore = false;
        inPeriod = limited = charges = false;
        holds = charging = 0.0;
        level = wanted;
    } else if (raises && wanted >= level - 1.0) {
        chargesNoMore = limited = charges = false;
        holds = charging = 0.0;
        inPeriod = true;
        level = wanted > level ? js::min(wanted, level + kBoostRate * now.time) : wanted;
    } else if (now.shifting) {
        inPeriod = true;
        if (wanted < level && !kept) {
            level = wanted;
            limited = true;
            holds = 0.0;
        }
        charges = false;
        charging = 0.0;
    } else if (!inPeriod) {
        inPeriod = true;
        const double could = js::min(most * share, lasting);
        if (!before && wanted < could - 1.0) {
            level = js::max(wanted, could - now.mostDrop);
            limited = true;
            holds = bigDrop ? 0.0 : kHold;
            if (holds <= 0.0 && level < kFree)
                level = wanted;
        } else if (wanted < level - 1.0 && !kept) {
            drop(given(), now.dropRate * now.time);
        } else {
            level = wanted;
        }
    } else if (kept && wanted < level) {
        // It stays as it is
    } else if (wanted < level - 1.0) {
        if (!limited && bigDrop)
            drop(given(), now.mostDrop);
        else if (holds > 0.0 && level <= lasting + 1.0)
            holds = js::max(0.0, holds - now.time);
        else
            drop(limited ? level : given(), now.dropRate * now.time);
    } else if (!limited) {
        level = wanted;
    }

    const double ceiling = js::min(level, most * share);
    const double fillMost = js::min(most * js::max(0.0, now.fillShare), lasting);
    const bool fillCapped = lasting < most || (raises && saves && now.boostCapped);
    const bool pressed = raises || now.throttle > Limits::kHelpsFrom;
    const double pedal =
        raises ? js::min(1.0, now.throttle)
               : js::max(0.0, js::min(1.0, (now.throttle - Limits::kHelpsFrom) / (1.0 - Limits::kHelpsFrom)));
    if (helps && !limited && pressed)
        fill = fillCapped ? js::min(fillMost, level) : fillMost;
    else
        fill = ceiling * (pressed ? 1.0 : 0.0);
    if (const double drive = ceiling * pedal; drive > 0.0) {
        charges = false;
        charging = 0.0;
        return drive;
    }

    // Where a joule is worth little here, all the throttle charges the battery
    if (flat && !slow && !now.shifting && managed && !raises && level <= 0.0 && !chargesNoMore) {
        const double from = now.chargeBelow >= kAlways ? kSlow : kChargesFrom;
        if (!charges && !keeps && now.speed >= from && now.worth < now.chargeBelow)
            charges = limited = true;
        if (charges && now.room > 0.0 && now.charge < 1.0) {
            if (!keeps)
                charging = js::min(Limits::kMost, charging + kChargeRate * now.time);
            if (charging > 0.0)
                return -js::min(charging, now.room / js::max(now.time, 1e-6));
        }
    }
    charges = false;
    charging = 0.0;
    return 0.0;
}

} // namespace lcd
