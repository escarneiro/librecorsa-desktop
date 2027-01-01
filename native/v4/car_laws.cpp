#include "v4/car_laws.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd::v4 {

// suspension_compliance.rs

AxleComplianceCoefficients resolveAxleCompliance(const AxleSuspensionData& spec, bool isFront) {
    const auto perN = [](std::optional<double> degPerKn) {
        return (degPerKn.value_or(0.0) * (std::numbers::pi / 180.0)) / 1000.0;
    };
    AxleComplianceCoefficients c;
    c.camberRadPerN = perN(spec.camberComplianceDegPerKn);
    c.latToeRadPerN = isFront ? 0.0 : perN(spec.latToeComplianceDegPerKn);
    c.longToeRadPerN = isFront ? 0.0 : perN(spec.longToeComplianceDegPerKn);
    c.active = c.camberRadPerN != 0.0 || c.latToeRadPerN != 0.0 || c.longToeRadPerN != 0.0;
    return c;
}

void stepWheelCompliance(WheelComplianceState& state, const AxleComplianceCoefficients& coeff, bool isLeft,
                         double fx, double fy, double h) {
    if (!coeff.active)
        return;
    const double alpha = js::min(1.0, h / kSuspensionComplianceTauS);
    if (coeff.camberRadPerN != 0.0) {
        const double targetCamber = -coeff.camberRadPerN * fy;
        state.camberComplianceRad += (targetCamber - state.camberComplianceRad) * alpha;
    }
    if (coeff.latToeRadPerN != 0.0 || coeff.longToeRadPerN != 0.0) {
        const double toeInLong = coeff.longToeRadPerN * fx;
        const double targetSteer = coeff.latToeRadPerN * fy + (isLeft ? -1.0 : 1.0) * toeInLong;
        state.rearToeComplianceRad += (targetSteer - state.rearToeComplianceRad) * alpha;
    }
}

// sim_realism.rs

SimRealismFlags flagsOf(SimRealism r) {
    switch (r) {
    case SimRealism::Casual:
        return kCasualRealism;
    case SimRealism::Standard:
        return kStandardRealism;
    case SimRealism::Full:
        break;
    }
    return kFullRealism;
}

std::string_view nameOf(SimRealism r) {
    switch (r) {
    case SimRealism::Casual:
        return "casual";
    case SimRealism::Standard:
        return "standard";
    case SimRealism::Full:
        break;
    }
    return "full";
}

double realismThermalGrip(double thermal, const SimRealismFlags& flags) {
    return 1.0 - (1.0 - thermal) * flags.thermalGripScale;
}

// kerb_hits.rs

void stepKerbHit(KerbHitState& s, double fzN, bool grounded, double staticN, double h) {
    const double gate = kKerbHitCountShare * staticN;
    s.loadFastN += (fzN - s.loadFastN) * (1.0 - exact::exp(-h / kKerbHitFastTauS));
    s.loadMeanN += (s.loadFastN - s.loadMeanN) * (1.0 - exact::exp(-h / kKerbHitTauS));
    s.hitN = grounded ? s.loadFastN - s.loadMeanN : 0.0;
    s.hitPowN2 += (s.hitN * s.hitN - s.hitPowN2) * (1.0 - exact::exp(-h / kKerbHitLevelTauS));
    s.sinceHitS += h;
    s.sinceFeltS += h;
    if (s.hitN < 0.0)
        s.feltArmed = true;
    if (s.feltArmed && s.hitN > kKerbHitFeltShare * staticN) {
        s.feltArmed = false;
        s.feltRun = s.sinceFeltS < kKerbHitRateHoldS ? s.feltRun + 1.0 : 1.0;
        s.sinceFeltS = 0.0;
    }
    if (s.hitN < 0.0)
        s.armed = true;
    if (s.armed && s.hitN > gate) {
        s.armed = false;
        const double gapHz = 1.0 / js::max(s.sinceHitS, 1e-3);
        s.hitRateHz = s.sinceHitS < kKerbHitRateHoldS
                          ? (s.hitRateHz > 0.0 ? 0.6 * s.hitRateHz + 0.4 * gapHz : gapHz)
                          : 0.0;
        s.sinceHitS = 0.0;
    } else if (s.sinceHitS > kKerbHitRateHoldS) {
        s.hitRateHz = 0.0;
    }
}

double rawKerbHitLevel(const KerbHitState& s, double staticN) {
    return staticN > 0.0 ? js::min(1.5, std::sqrt(s.hitPowN2) / (kKerbHitFullShare * staticN)) : 0.0;
}

double kerbHitLevel(const KerbHitState& s, double staticN) {
    if (s.feltRun >= 2.0 && s.sinceFeltS < kKerbHitRateHoldS)
        return js::min(1.0, rawKerbHitLevel(s, staticN) / kKerbFeelFullLevel);
    return 0.0;
}

// stall_controller.rs

double clutchPedalEngagement(double pedal) {
    if (pedal >= kClutchBiteStart)
        return 0.0;
    if (pedal <= kClutchBiteLock)
        return 1.0;
    const double u = (kClutchBiteStart - pedal) / (kClutchBiteStart - kClutchBiteLock);
    return jsPow(u, 2.2);
}

double stallSpeedRpm(double idleRpm) {
    return js::max(350.0, idleRpm * 0.42);
}

double stallSpeedRadS(double idleRpm) {
    return stallSpeedRpm(idleRpm) * (std::numbers::pi / 30.0);
}

double StallController::recoverIfAuto(double engineOmega, double idleOmega) {
    if (stalled_) {
        reset();
        return js::max(engineOmega, idleOmega);
    }
    lowRpmTimerS_ = 0.0;
    restartTimerS_ = 0.0;
    return engineOmega;
}

double StallController::step(const StallStepInput& i) {
    const double dt = i.dt;
    if (stalled_) {
        const bool disengaged = !i.inGear || i.clutchPedal >= kClutchBiteStart;
        const bool bumpStart = i.inGear && i.engage > 0.4 && i.wheelSideForwardOmega >= i.idleOmega * 0.7 &&
                               i.engineOmega >= i.stallOmega * 1.1;
        if (bumpStart) {
            reset();
            return i.engineOmega;
        }
        if (disengaged) {
            const double crankRate = i.throttle > 0.05 ? 2.0 : 1.0;
            restartTimerS_ += dt * crankRate;
            const double crankTarget = i.idleOmega * 0.5;
            double nextOmega = i.engineOmega;
            if (nextOmega < crankTarget)
                nextOmega = js::min(crankTarget, nextOmega + (crankTarget / kEngineRestartCrankS) * dt * 1.5);
            if (restartTimerS_ >= kEngineRestartCrankS) {
                reset();
                return js::max(nextOmega, i.idleOmega);
            }
            return nextOmega;
        }
        restartTimerS_ = js::max(0.0, restartTimerS_ - dt * 2.0);
        return i.engineOmega;
    }
    if (i.inGear && i.engage > 0.1 && i.engineOmega < i.stallOmega) {
        lowRpmTimerS_ += dt;
        if (lowRpmTimerS_ >= kEngineStallDelayS) {
            stalled_ = true;
            restartTimerS_ = 0.0;
        }
    } else {
        lowRpmTimerS_ = js::max(0.0, lowRpmTimerS_ - dt * 2.0);
    }
    return i.engineOmega;
}

// straight_mode_zones.rs

namespace {

double wrap01(double x) {
    return std::fmod(std::fmod(x, 1.0) + 1.0, 1.0);
}

} // namespace

bool inLapWindowOf(double p, double start, double end) {
    return start <= end ? p >= start && p <= end : p >= start || p <= end;
}

bool inDelayedLapWindow(double p, double start, double end, double delay) {
    if (delay <= 0.0)
        return inLapWindowOf(p, start, end);
    return wrap01(end - start) > delay && inLapWindowOf(p, wrap01(start + delay), end);
}

std::vector<LapWindow> mergeLapWindows(const std::vector<LapWindow>& windows) {
    std::vector<std::array<double, 2>> pieces;
    for (const LapWindow& w : windows) {
        const double a = wrap01(w.start);
        const double b = w.end >= 1.0 ? 1.0 : wrap01(w.end);
        if (a <= b) {
            pieces.push_back({a, b});
        } else {
            pieces.push_back({a, 1.0});
            pieces.push_back({0.0, b});
        }
    }
    for (std::size_t k = 1; k < pieces.size(); ++k) {
        std::size_t m = k;
        while (m > 0 && pieces[m][0] - pieces[m - 1][0] < 0.0) {
            std::swap(pieces[m], pieces[m - 1]);
            --m;
        }
    }
    std::vector<std::array<double, 2>> merged;
    for (const auto& [a, b] : pieces) {
        if (!merged.empty() && a <= merged.back()[1] + 1e-9)
            merged.back()[1] = js::max(merged.back()[1], b);
        else
            merged.push_back({a, b});
    }
    if (merged.size() > 1 && merged[0][0] <= 1e-9 && merged.back()[1] >= 1.0 - 1e-9) {
        const auto head = merged.front();
        merged.erase(merged.begin());
        merged.back() = {merged.back()[0], head[1]};
    }
    std::vector<LapWindow> out;
    for (const auto& [start, end] : merged)
        out.push_back({start, end >= 1.0 ? 1.0 : end});
    return out;
}

std::optional<std::pair<LapWindow, double>> lapWindowFor(double p, const std::vector<LapWindow>& windows,
                                                         double lapM, double reachM) {
    if (!std::isfinite(p))
        return std::nullopt;
    std::optional<std::pair<LapWindow, double>> best;
    for (const LapWindow& w : windows) {
        if (inLapWindowOf(p, w.start, w.end))
            return std::pair{w, 0.0};
        const double aheadM = wrap01(w.start - p) * lapM;
        if (aheadM <= reachM && (!best || aheadM < best->second))
            best = std::pair{w, aheadM};
    }
    return best;
}

} // namespace lcd::v4
