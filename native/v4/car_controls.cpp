#include "v4/car_state.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

/// The driver's controls on the car (upstream's `vehicle/controls.rs`): inputs cleaned, gears asked for by
/// paddle, drum or the automatic, and the rear flap (DRS, or the straight mode of 2026)
namespace lcd::v4 {

namespace {

double fin(double v) {
    return std::isfinite(v) ? v : 0.0;
}

double frac(double x) {
    return std::fmod(std::fmod(x, 1.0) + 1.0, 1.0);
}

VehicleEvent gearEvent(int g) {
    VehicleEvent e;
    e.kind = VehicleEvent::Kind::Gear;
    e.gear = g;
    return e;
}

} // namespace

VehicleInputs VehiclePhysics::sanitizeInputs(const VehicleInputs& i) {
    const auto c = [](double v, double lo, double hi) { return clampTs(fin(v), lo, hi); };
    const auto c01 = [&c](const std::optional<double>& v) -> std::optional<double> {
        if (v) {
            return c(*v, 0.0, 1.0);
        }
        return std::nullopt;
    };
    VehicleInputs o;
    o.throttle = c(i.throttle, 0.0, 1.0);
    o.brake = c(i.brake, 0.0, 1.0);
    o.ignitionCut = c01(i.ignitionCut);
    o.steer = c(i.steer, -1.0, 1.0);
    if (i.brakeWheelScale) {
        const auto& s = *i.brakeWheelScale;
        o.brakeWheelScale =
            std::array<double, 4>{c(s[0], 0.0, 1.0), c(s[1], 0.0, 1.0), c(s[2], 0.0, 1.0), c(s[3], 0.0, 1.0)};
    }
    o.clutch = c01(i.clutch);
    o.handbrake = c01(i.handbrake);
    o.shiftUp = i.shiftUp == true;
    o.shiftDown = i.shiftDown == true;
    o.neutral = i.neutral == true;
    if (i.selectGear && (*i.selectGear == -1 || *i.selectGear == 1)) {
        o.selectGear = i.selectGear;
    }
    o.drs = i.drs == true;
    return o;
}

void VehiclePhysics::handleEdges(const VehicleInputs& inp) {
    const bool up = inp.shiftUp == true;
    const bool down = inp.shiftDown == true;
    const bool neutral = inp.neutral == true;
    const bool drs = inp.drs == true;
    if (up && !prevInputs.shiftUp) {
        paddleShift(1, inp);
    }
    if (down && !prevInputs.shiftDown) {
        paddleShift(-1, inp);
    }
    if (neutral && !prevInputs.neutral) {
        selectNeutral();
    }
    if (inp.selectGear && *inp.selectGear != prevInputs.selectGear) {
        selectGear(*inp.selectGear);
    }
    if (drs && !prevInputs.drs) {
        if (drsOpen || drsQueue) {
            drsRequested = false;
            drsQueue.reset();
        } else {
            drsRequested = true;
        }
    }
    prevInputs.shiftUp = up;
    prevInputs.shiftDown = down;
    prevInputs.neutral = neutral;
    prevInputs.selectGear = inp.selectGear.value_or(0);
    prevInputs.drs = drs;
}

void VehiclePhysics::paddleShift(std::int8_t dir, const VehicleInputs& inp) {
    if (shiftTimer > 0.0 || patternLockS > 0.0) {
        pendingShift = dir;
        return;
    }
    if (config.gearbox.pattern == GearPattern::Motorcycle && !autoShift) {
        motorcycleShift(dir, inp);
        return;
    }
    if (requestShift(gear + dir, false)) {
        manualShift.shifted(dir, gear);
    }
}

void VehiclePhysics::motorcycleShift(std::int8_t dir, const VehicleInputs& inp) {
    const int from = gear;
    const bool walking = velocity.length() < kMotoWalkingMs;
    const bool clutchPulled = inp.clutch.value_or(0.0) > kMotoClutchPulled;
    int target = 0;
    if (from == 0) {
        target = dir > 0 ? 2 : walking && inp.brake > kMotoReverseBrake ? -1 : 1;
    } else if (from < 0) {
        target = dir > 0 ? 0 : from;
    } else if (from == 1) {
        target = dir > 0 ? (clutchPulled || walking ? 0 : 2) : 1;
    } else if (from == 2 && dir < 0) {
        target = clutchPulled || walking ? 0 : 1;
    } else {
        target = from + dir;
    }
    if (target == from) {
        return;
    }
    if (requestShift(target, true) && std::max(from, gear) <= 2) {
        patternLockS = kMotoLockoutS;
    }
}

void VehiclePhysics::selectNeutral() {
    pendingShift = 0;
    manualShift.clear();
    if (gear == 0) {
        return;
    }
    gear = 0;
    shiftTimer = config.gearbox.shiftTimeS;
    emit(gearEvent(0));
}

void VehiclePhysics::selectGear(std::int8_t g) {
    pendingShift = 0;
    manualShift.clear();
    requestShift(g, false);
}

bool VehiclePhysics::autoRequestShift(int target) {
    const bool shifted = requestShift(target, false);
    v4Drive.revMatch = v4Drive.revMatch || (shifted && sinceDownshiftS == 0.0);
    return shifted;
}

bool VehiclePhysics::requestShift(int target, bool drum) {
    if (gear == 0) {
        updateBasis();
    }
    const double forwardMs = gear == 0 ? velocity.dot(ez) : 0.0;
    const bool fromNeutralMoving = forwardMs > kStandstillMs;
    if (fromNeutralMoving && !drum) {
        target = gearForSpeed(forwardMs);
    }
    const auto n = static_cast<int>(config.gearbox.ratios.size());
    const int g = std::clamp(target, -1, n);
    if (g == gear) {
        return false;
    }
    if (g == 0 && gear > 0 && !drum && velocity.length() > kStandstillMs) {
        return false;
    }
    if (g > 0 && (g < gear || (drum && fromNeutralMoving))) {
        updateBasis();
        const auto& dn = config.gearbox.downshift;
        const double margin = dn && dn->overRevRpm ? *dn->overRevRpm : -200.0;
        const double road = roadRpm(g, std::nullopt);
        const auto& gb = config.gearbox;
        const double meets =
            js::max(road, std::abs(drivenOmega()) * gb.ratios[static_cast<std::size_t>(g - 1)] *
                              gb.finalDrive * kRads2Rpm);
        if (meets > config.gearbox.gears.redlineRpm + margin) {
            return false;
        }
    }
    if (g < 0 && velocity.length() > kStandstillMs) {
        return false;
    }
    const bool down = g > 0 && g < gear;
    v4Drive.revMatch = false;
    v4Drive.upshiftSlips = gear > 0 && g > gear && v4UpshiftClutchNm.has_value();
    if (g > gear) {
        sinceUpshiftS = 0.0;
    }
    if (down) {
        sinceDownshiftS = 0.0;
    }
    {
        const auto& gb = config.gearbox;
        if (gb.upshiftCutS && *gb.upshiftCutS != 0.0 && !std::isnan(*gb.upshiftCutS) && !gb.upshiftNeutralS &&
            gear > 0 && g > gear && clutchEngagement > 0.5) {
            engineOmega *=
                gb.ratios[static_cast<std::size_t>(g - 1)] / gb.ratios[static_cast<std::size_t>(gear - 1)];
        }
    }
    const double redline = config.gearbox.gears.redlineRpm;
    const bool hasDownshift = config.gearbox.downshift.has_value();
    gear = g;
    powerCapOmegaStep = 0.0;
    const auto& gb = config.gearbox;
    shiftTimer = down ? gb.downshiftTimeS.value_or(gb.shiftTimeS) : gb.shiftTimeS;
    if (fromNeutralMoving && !stall.stalled()) {
        engineOmega = js::max(engineOmega, js::min(roadRpm(g, std::nullopt), redline) * kRpm2Rads);
    }
    if (down && !hasDownshift && clutchEngagement > 0.5 && !stall.stalled()) {
        const double t = js::min(roadRpm(g, std::nullopt), redline) * kRpm2Rads;
        engineOmega = js::max(engineOmega, t);
    }
    emit(gearEvent(g));
    return true;
}

void VehiclePhysics::autoShiftFor(double throttle, double brake) {
    if (!autoShift || shiftTimer > 0.0 || v4Drive.revMatch) {
        return;
    }
    if (gear == 0 && throttle > 0.1) {
        requestShift(1, false);
        return;
    }
    if (gear < 1) {
        return;
    }
    updateBasis();
    const double road = roadRpm(gear, std::nullopt);
    const auto topGear = static_cast<int>(config.gearbox.ratios.size());
    const auto& sched = autoShiftSchedule;
    const bool bySpin = sched.upshiftWhileSpinning && gear < topGear &&
                        roadRpm(gear + 1, std::nullopt) >= sched.lugRpm + sched.downshiftMarginRpm;
    bool closed = clutchEngagement >= 0.99;
    if (closed) {
        const double rpmNow = rpm();
        const double drivenRpm = std::abs(drivenOmega() * totalRatio()) * kRads2Rpm;
        closed = std::abs(rpmNow - drivenRpm) < 0.05 * js::max(rpmNow, drivenRpm);
    }
    double engineRpm =
        closed ? js::min(rpm(), bySpin ? std::numeric_limits<double>::infinity() : road * 1.3) : road;
    if (!bySpin && gear < topGear && road < sched.upshiftRpm - sched.downshiftMarginRpm &&
        roadRpm(gear + 1, std::nullopt) < sched.downshiftRpm) {
        engineRpm = js::min(engineRpm, road);
    }
    const double lower = roadRpm(gear - 1, std::nullopt);
    bool grounded = false;
    double spin = -std::numeric_limits<double>::infinity();
    for (const std::size_t i : allDrivenWheels) {
        grounded = grounded || wheels[i].fz > 1.0;
        spin = js::max(spin, wheels[i].slipRatio);
    }
    auto& a = autoShiftIn;
    a.gear = gear;
    a.topGear = topGear;
    a.engineRpm = engineRpm;
    a.roadRpm = road;
    a.lowerGearRpm = lower;
    a.throttle = throttle;
    a.brake = brake;
    a.sinceUpshiftS = sinceUpshiftS;
    a.sinceDownshiftS = sinceDownshiftS;
    a.drivenGrounded = grounded;
    a.drivenSpinning = spin > 0.14;
    const std::int8_t shift = lcd::v4::autoShift(autoShiftIn, autoShiftSchedule, manualShift);
    if (shift == 0) {
        const AutoShiftInput kept = autoShiftIn;
        if (aiKickdown && kickdownWanted(kept) && autoDownshiftSuits(false)) {
            autoRequestShift(gear - 1);
        }
        return;
    }
    if (shift < 0 && !autoDownshiftSuits(true)) {
        return;
    }
    const bool throughSpin = shift > 0 && autoShiftIn.drivenSpinning && road < autoShiftSchedule.upshiftRpm;
    if (autoRequestShift(gear + shift) && throughSpin) {
        manualShift.shifted(1, gear);
    }
}

bool VehiclePhysics::autoDownshiftSuits(bool byLanding) const {
    if (gear < 2) {
        return true;
    }
    const double here = roadRpm(gear, std::nullopt);
    if (here < autoShiftSchedule.lugRpm) {
        return true;
    }
    const double redline = config.gearbox.gears.redlineRpm;
    if (gear == 2 && here >= kV4AutoFirstGearBelow * redline) {
        return false;
    }
    const double land = kV4AutoDownshiftLand * redline;
    const double cap =
        autoShiftSchedule.brakeDownshift ? js::min(autoShiftSchedule.brakeDownshift->rpm, land) : land;
    return !byLanding || roadRpm(gear - 1, std::nullopt) <= cap;
}

bool VehiclePhysics::kickdownWanted(const AutoShiftInput& a) const {
    if (a.gear < 2 || a.throttle < kAiKickdownThrottle || a.brake > 0.05) {
        return false;
    }
    if (!a.clutchClosed || !a.drivenGrounded || a.drivenSpinning) {
        return false;
    }
    if (a.sinceUpshiftS < kAiKickdownAfterUpshiftS || a.sinceDownshiftS < kAiKickdownAfterDownshiftS) {
        return false;
    }
    if (a.lowerGearRpm > kAiKickdownRpmShare * autoShiftSchedule.upshiftRpm) {
        return false;
    }
    const auto powerIn = [this](int g, double r) {
        return luts.power.evaluate(r) *
               (luts.torqueByGear ? luts.torqueByGear->evaluate(static_cast<double>(g)) : 1.0);
    };
    return powerIn(a.gear - 1, a.lowerGearRpm) >= kAiKickdownPowerGain * powerIn(a.gear, a.roadRpm);
}

const FlapStretchCache& VehiclePhysics::flapStretchInfo() {
    const bool gated = drsGatedByDetection;
    if (!flapStretchCache || flapStretchCache->gated != gated) {
        std::vector<LapWindow> src;
        for (const auto& z : drsZones) {
            src.push_back(LapWindow{z.start, z.end});
        }
        if (!gated) {
            src.insert(src.end(), straightZones.begin(), straightZones.end());
        }
        std::vector<LapWindow> list = mergeLapWindows(src);
        const double lead = lapLengthM > 0.0 ? kStraightNoticeM / lapLengthM : 0.0;
        std::vector<double> noticeAt;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const LapWindow w = list[i];
            const double at = frac(w.start - lead);
            double value = at;
            for (std::size_t j = 0; j < list.size(); ++j) {
                if (j != i && inLapWindowOf(at, list[j].start, list[j].end)) {
                    value = list[j].end;
                    break;
                }
            }
            noticeAt.push_back(value);
        }
        flapStretchCache = FlapStretchCache{gated, std::move(list), std::move(noticeAt)};
    }
    return *flapStretchCache;
}

void VehiclePhysics::updateDrs(const VehicleInputs& inp, double dt, const VehicleEnv& env) {
    if (flapsFromOutside) {
        const double open = clampTs(*flapsFromOutside, 0.0, 1.0);
        if ((open > 0.0) != drsOpen) {
            drsOpen = open > 0.0;
            VehicleEvent e;
            e.kind = VehicleEvent::Kind::ChangedDrsOpen;
            e.open = drsOpen;
            emit(e);
        }
        drsBlend = open;
        telemetry.drsOpen = drsOpen;
        return;
    }
    bool inZone = true;
    bool armed = true;
    double p = std::numeric_limits<double>::quiet_NaN();
    if (env.locateProgress && std::isfinite(position.x) && std::isfinite(position.z)) {
        p = env.locateProgress(position.x, position.z);
        const double prev = trackProgress;
        if (std::isfinite(prev) && std::isfinite(p)) {
            const bool wrapped = prev > 0.9 && p < 0.1;
            if (ers2026 && config.ers.runUp == ErsRunUp::Fill) {
                if (ersRunUpFromM && p * lapLengthM >= *ersRunUpFromM) {
                    ersRunUpFillArmed = true;
                }
                if (wrapped && ersRunUpFillArmed) {
                    ersEnergyJ = config.ers.ersMaxCharge;
                    ersRunUpFillArmed = false;
                }
            }
            if (wrapped) {
                ersOutLap = false;
                resetLapEnergy(true);
            }
            double d = p - prev;
            if (d > 0.5) {
                d -= 1.0;
            } else if (d < -0.5) {
                d += 1.0;
            }
            if (d > 0.0 && d < 0.05 && drsFitted) {
                for (std::size_t zi = 0; zi < drsZones.size(); ++zi) {
                    const double ahead = frac(drsZones[zi].detection - prev);
                    if (ahead > 0.0 && ahead <= d) {
                        const bool eligible = !env.drsEligibleAtDetection || env.drsEligibleAtDetection(zi);
                        drsArmedZones[zi] = eligible;
                        VehicleEvent e;
                        e.kind = VehicleEvent::Kind::DrsDetection;
                        e.zone = zi;
                        e.eligible = eligible;
                        emit(e);
                    }
                }
                if (!drsGatedByDetection && lapLengthM > 0.0) {
                    bool aheadNotice = false;
                    for (const double at : flapStretchInfo().noticeAt) {
                        const double ahead = frac(at - prev);
                        if (ahead > 0.0 && ahead <= d) {
                            aheadNotice = true;
                            break;
                        }
                    }
                    if (aheadNotice) {
                        VehicleEvent e;
                        e.kind = VehicleEvent::Kind::StraightModeAhead;
                        emit(e);
                    }
                }
            }
        }
        trackProgress = p;
        const double delay = flapsLowGrip == true && lapLengthM > 0.0 ? kLowGripZoneDelayM / lapLengthM : 0.0;
        std::optional<std::size_t> zone;
        if (std::isfinite(p)) {
            for (std::size_t k = 0; k < drsZones.size(); ++k) {
                if (inDelayedLapWindow(p, drsZones[k].start, drsZones[k].end, delay)) {
                    zone = k;
                    break;
                }
            }
        }
        if (lastDrsZone && zone != lastDrsZone) {
            drsArmedZones[*lastDrsZone] = false;
        }
        lastDrsZone = zone;
        bool straight = false;
        if (!zone && !drsGatedByDetection && std::isfinite(p)) {
            for (const auto& z : straightZones) {
                if (inDelayedLapWindow(p, z.start, z.end, delay)) {
                    straight = true;
                    break;
                }
            }
        }
        inZone = zone.has_value() || straight;
        armed = straight || (zone && (!drsGatedByDetection || drsArmedZones[*zone]));
    }
    if (!drsFitted) {
        inZone = false;
        armed = false;
    }
    const bool dryEnough = (flapsLowGrip.has_value() || isRearFlapAllowedInWet(wetness)) &&
                           !(env.flapsBarred && env.flapsBarred());
    telemetry.drsZone = inZone;
    telemetry.drsAvailable = inZone && armed && dryEnough;
    const bool braking = inp.brake > 0.05;
    const bool lifted = braking || inp.throttle < config.aero.drsCloseThrottle;
    const bool canOpen = inZone && armed && dryEnough && !lifted;
    if (drsRequested && !drsOpen && !canOpen) {
        drsRequested = false;
        std::optional<std::pair<LapWindow, double>> target;
        if (drsFitted && lapLengthM > 0.0) {
            const double lapM = lapLengthM;
            target = lapWindowFor(p, flapStretchInfo().list, lapM, kFlapPressReachM);
        }
        if (target && !flapBarred(target->first, p, dryEnough)) {
            drsQueue = DrsQueue{target->first, false, 0.0};
        }
    }
    if (drsQueue) {
        DrsQueue q = *drsQueue;
        q.waitedS += dt;
        const bool onIt = inLapWindowOf(p, q.window.start, q.window.end);
        q.reached = q.reached || onIt;
        drsQueue = q;
        if (q.waitedS > kFlapPressMaxWaitS || (q.reached && !onIt) || (onIt && braking) ||
            flapBarred(q.window, p, dryEnough)) {
            drsQueue.reset();
        } else if (onIt && canOpen) {
            drsRequested = true;
            drsQueue.reset();
        }
    }
    telemetry.drsQueued = drsQueue.has_value();
    const bool open = drsRequested && canOpen;
    if (!open) {
        drsRequested = false;
    }
    if (open != drsOpen) {
        drsOpen = open;
        VehicleEvent e;
        e.kind = VehicleEvent::Kind::ChangedDrsOpen;
        e.open = open;
        emit(e);
    }
    const double rate = dt / js::max(1e-3, config.aero.drsTransitionS);
    drsBlend = clampTs(drsBlend + (open ? rate : -rate), 0.0, 1.0);
}

bool VehiclePhysics::flapBarred(const LapWindow& w, double p, bool dryEnough) const {
    if (!dryEnough) {
        return true;
    }
    if (!drsGatedByDetection) {
        return false;
    }
    for (std::size_t zi = 0; zi < drsZones.size(); ++zi) {
        const auto& z = drsZones[zi];
        if (!drsArmedZones[zi] && inLapWindowOf(p, z.detection, z.end) &&
            inLapWindowOf(std::fmod(z.start + frac(z.end - z.start) / 2.0, 1.0), w.start, w.end)) {
            return true;
        }
    }
    return false;
}

} // namespace lcd::v4
