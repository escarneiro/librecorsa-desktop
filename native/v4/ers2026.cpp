#include "v4/ers2026.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

namespace lcd::v4 {

namespace {
constexpr double kSuperclipEntryKmh = 245.0;
constexpr double kPendingThrottle = 0.98;
constexpr double kPendingS = 1.0;
constexpr double kFlatOut = 0.95;
} // namespace

double F1EnergyCircuit::recharge(EnergySession session) const {
    switch (session) {
    case EnergySession::Race:
        return rechargeRaceJ;
    case EnergySession::Practice:
        return rechargePracticeJ;
    case EnergySession::TimeTrial:
        return rechargeTimeTrialJ;
    }
    return rechargeRaceJ;
}

double F1EnergyCircuit::speedThresholdKmh(double lapS) const {
    double kmh = kF12026Ers.limitFreeBelowKmh;
    for (const auto& w : threshold) {
        if (inStretch(lapS, w.stretch)) {
            kmh = js::max(kmh, w.kmh);
        }
    }
    return kmh;
}

bool inStretch(double s, const LapStretch& w) {
    return w.fromM <= w.toM ? s >= w.fromM && s <= w.toM : s >= w.fromM || s <= w.toM;
}

double cutEnergyJ(double fromW, double rateWps) {
    const auto& r = kF12026Ers;
    if (fromW <= r.limitFreeBelowW) {
        return kCutEnergyMarginJ;
    }
    return kCutEnergyMarginJ + (0.5 * (fromW + r.limitFreeBelowW) * (fromW - r.limitFreeBelowW)) / rateWps;
}

double maxSafeDeployW(double energyJ, double rateWps) {
    if (energyJ <= kCutEnergyMarginJ) {
        return 0.0;
    }
    const auto& r = kF12026Ers;
    const double p0 = r.limitFreeBelowW;
    return js::min(r.maxDcW, std::sqrt(p0 * p0 + 2.0 * rateWps * (energyJ - kCutEnergyMarginJ)));
}

double ersKDeployLimitW(double speedKmh, bool overtake, ErsCurveSet curves, bool alt1) {
    const double v = js::max(0.0, speedKmh);
    double kw = 0.0;
    if (curves == ErsCurveSet::Rev1) {
        if (overtake) {
            kw = v >= 310.0 ? 0.0 : v >= 300.0 ? 4650.0 - 15.0 * v : 750.0 - 2.0 * v;
        } else {
            kw = v >= 300.0 ? 0.0 : 1050.0 - 3.5 * v;
        }
    } else if (overtake) {
        kw = v >= 355.0 ? 0.0 : 7100.0 - 20.0 * v;
    } else if (alt1) {
        kw = v >= 345.0 ? 0.0 : v >= 340.0 ? 6900.0 - 20.0 * v : v >= 310.0 ? 1800.0 - 5.0 * v : 250.0;
    } else {
        kw = v >= 345.0 ? 0.0 : v >= 340.0 ? 6900.0 - 20.0 * v : 1800.0 - 5.0 * v;
    }
    return js::max(0.0, js::min(kF12026Ers.maxDcW, kw * 1000.0));
}

double ersValueSPerMj(double speedMs, double toBrakeM, double massKg) {
    if (!std::isfinite(toBrakeM)) {
        return std::numeric_limits<double>::infinity();
    }
    const double v = js::max(5.0, speedMs);
    return (1e6 * js::max(0.0, toBrakeM)) / (massKg * v * v * v);
}

void Ers2026Control::release() {
    auto& s = s_;
    s.inPeriod = false;
    s.limited = false;
    s.superclipping = false;
    s.superclipInhibited = false;
    s.prevFlatOut = false;
    s.holdS = 0.0;
    s.superclipW = 0.0;
    deployCeilingW = 0.0;
    fillCeilingW = 0.0;
    s.boostFromW = 0.0;
    s.flatS = 0.0;
}

double Ers2026Control::step(const ErsStepInput& i) {
    const auto& r = kF12026Ers;
    auto& st = s_;
    if (st.standingStart && i.speedKmh >= r.standingStartKmh) {
        st.standingStart = false;
    }
    const double share = js::max(0.0, i.share);
    const bool flatOut = i.throttle >= kFlatOut;
    const bool wasFlatOut = st.prevFlatOut;
    st.prevFlatOut = flatOut;
    st.flatS = i.throttle >= kPendingThrottle ? st.flatS + i.h : 0.0;
    const bool alt1 = i.alt1Sector && st.flatS >= kPendingS;
    double capW = ersKDeployLimitW(i.speedKmh, i.overtake, i.curves, alt1);
    if (i.overtake && i.overtakeShare < 1.0) {
        const double normalW = ersKDeployLimitW(i.speedKmh, false, i.curves, alt1);
        capW = normalW + js::max(0.0, i.overtakeShare) * (capW - normalW);
    }
    const double fullW = r.maxDcW * share;
    const bool managed = !std::isnan(i.deployAboveSPerMj);
    const bool managedCut = managed && (std::isnan(i.valueSPerMj) || i.valueSPerMj <= i.deployAboveSPerMj);
    if (i.boost && !st.boostHeld) {
        st.boostFromW = js::max(0.0, lastDcW);
    } else if (i.boost && !managedCut && !st.limited) {
        st.boostFromW = js::max(st.boostFromW, js::max(0.0, lastDcW));
    }
    st.boostHeld = i.boost;
    const bool boostRaises = st.boostHeld && !i.boostHoldOnly;
    const bool boostHolds = st.boostHeld && i.boostHoldOnly;
    const bool slow = i.speedKmh < i.slowBelowKmh;
    const bool liftedOrSlow = !flatOut || slow;
    if (!flatOut) {
        st.superclipInhibited = false;
    }
    const double energyJ = i.soc * r.storeJ;
    const double safeW = st.standingStart ? 0.0 : maxSafeDeployW(energyJ, i.cutRateWps);
    double wantW = fullW;
    if (managedCut && !boostRaises) {
        wantW = 0.0;
    } else if (boostRaises && managedCut && i.boostCapped) {
        wantW = js::min(fullW, js::max(st.boostFromW, kBoostRaceFloorW));
    }
    wantW = js::min(wantW, safeW);
    const bool allowed = wantW > 0.0;
    if (liftedOrSlow || i.resetSector) {
        if (slow && flatOut && st.superclipping) {
            st.superclipInhibited = true;
        }
        if (i.resetSector) {
            st.superclipInhibited = false;
        }
        st.inPeriod = false;
        st.limited = false;
        st.superclipping = false;
        st.holdS = 0.0;
        st.superclipW = 0.0;
        st.levelW = wantW;
    } else if (boostRaises && wantW >= st.levelW - 1.0) {
        st.superclipInhibited = false;
        st.limited = false;
        st.superclipping = false;
        st.holdS = 0.0;
        st.superclipW = 0.0;
        st.inPeriod = true;
        st.levelW = wantW > st.levelW ? js::min(wantW, st.levelW + kBoostRampWps * i.h) : wantW;
    } else if (i.shifting && !i.demandRampsThroughShift) {
        st.inPeriod = true;
        if (wantW < st.levelW && !(boostHolds && st.levelW <= safeW + 1.0)) {
            st.levelW = wantW;
            st.limited = true;
            st.holdS = 0.0;
        }
        st.superclipping = false;
        st.superclipW = 0.0;
    } else if (!st.inPeriod) {
        st.inPeriod = true;
        const bool bigCut = i.cutStepW > r.limitStepW;
        if (!wasFlatOut && wantW < js::min(capW * share, safeW) - 1.0) {
            const double startW = js::min(capW * share, safeW);
            st.levelW = js::max(wantW, startW - i.cutStepW);
            if (i.minCutW > 0.0) {
                st.levelW = js::max(0.0, js::min(st.levelW, startW - i.minCutW));
            }
            st.limited = true;
            st.holdS = bigCut ? 0.0 : r.limitHoldS;
            if (st.holdS <= 0.0 && st.levelW < r.limitFreeBelowW) {
                st.levelW = wantW;
            }
        } else if (wantW < st.levelW - 1.0 && !(boostHolds && st.levelW <= safeW + 1.0)) {
            const double from = js::min(st.levelW, js::max(0.0, lastDcW));
            st.levelW = js::max(wantW, from - i.cutRateWps * i.h);
            if (st.levelW < r.limitFreeBelowW) {
                st.levelW = wantW;
            }
            st.limited = true;
            st.holdS = 0.0;
        } else {
            st.levelW = wantW;
        }
    } else if (boostHolds && st.levelW <= safeW + 1.0 && wantW < st.levelW) {
        // held where it is
    } else if (wantW < st.levelW - 1.0) {
        const bool bigCut = i.cutStepW > r.limitStepW;
        if (!st.limited && bigCut) {
            const double from = js::min(st.levelW, js::max(0.0, lastDcW));
            st.levelW = js::max(wantW, from - i.cutStepW);
            if (st.levelW < r.limitFreeBelowW) {
                st.levelW = wantW;
            }
            st.limited = true;
            st.holdS = 0.0;
        } else if (st.holdS > 0.0 && st.levelW <= safeW + 1.0) {
            st.holdS = js::max(0.0, st.holdS - i.h);
        } else {
            st.holdS = 0.0;
            const double from = st.limited ? st.levelW : js::min(st.levelW, js::max(0.0, lastDcW));
            st.levelW = js::max(wantW, from - i.cutRateWps * i.h);
            if (st.levelW < r.limitFreeBelowW) {
                st.levelW = wantW;
            }
            st.limited = true;
        }
    } else if (!st.limited) {
        st.levelW = wantW;
    }
    deployCeilingW = js::min(st.levelW, capW * share);
    const double fillCapW = js::min(capW * js::max(0.0, i.fillShare), safeW);
    const bool cappedFill = safeW < capW || (boostRaises && managedCut && i.boostCapped);
    const double deployPedal =
        boostRaises
            ? js::min(1.0, i.throttle)
            : js::max(0.0, js::min(1.0, (i.throttle - kDeployThrottleStart) / (1.0 - kDeployThrottleStart)));
    const bool pedalOn = boostRaises || i.throttle > kDeployThrottleStart;
    if (allowed && !st.limited && pedalOn) {
        fillCeilingW = cappedFill ? js::min(fillCapW, st.levelW) : fillCapW;
    } else {
        fillCeilingW = deployCeilingW * (pedalOn ? 1.0 : 0.0);
    }
    const double deployW = deployCeilingW * deployPedal;
    if (deployW > 0.0) {
        st.superclipping = false;
        st.superclipW = 0.0;
        return deployW;
    }
    if (!liftedOrSlow && !i.shifting && managed && !boostRaises && st.levelW <= 0.0 &&
        !st.superclipInhibited) {
        const double minEntryKmh = i.superclipBelowSPerMj >= 1e6 ? r.limitFreeBelowKmh : kSuperclipEntryKmh;
        if (!st.superclipping && !boostHolds && i.speedKmh >= minEntryKmh &&
            i.valueSPerMj < i.superclipBelowSPerMj) {
            st.superclipping = true;
            st.limited = true;
        }
        if (st.superclipping && i.superclipRoomJ > 0.0 && i.soc < 1.0) {
            if (!boostHolds) {
                st.superclipW = js::min(kSuperclipDcW, st.superclipW + kSuperclipRampWps * i.h);
            }
            if (st.superclipW > 0.0) {
                return -js::min(st.superclipW, i.superclipRoomJ / js::max(i.h, 1e-6));
            }
        }
    }
    st.superclipping = false;
    st.superclipW = 0.0;
    return 0.0;
}

} // namespace lcd::v4
