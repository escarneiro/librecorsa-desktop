#include "v4/car_state.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <limits>
#include <numbers>

/// The engine, clutch, gearbox, hybrid and differential (upstream's `vehicle/drivetrain.rs`)
namespace lcd::v4 {

namespace {
constexpr double kRevMatchMaxS = 0.5;
constexpr double kRevMatchNear = 0.02;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = std::numbers::pi;

double wetClip(double wetness, double latG) {
    return js::max(0.35, (1.0 - 0.32 * wetness) * (1.0 - 0.18 * js::min(1.5, std::abs(latG)) * wetness));
}
} // namespace

double VehiclePhysics::totalRatio() const {
    const GearBoxData& gb = config.gearbox;
    if (gear > 0) {
        return gb.ratios[static_cast<std::size_t>(gear - 1)] * gb.finalDrive;
    }
    if (gear < 0) {
        return -gb.reverse * gb.finalDrive;
    }
    return 0.0;
}

double VehiclePhysics::roadRpm(int g, std::optional<double> speedMs) const {
    const double speed = speedMs ? *speedMs : std::abs(velocity.dot(ez));
    const GearBoxData& gb = config.gearbox;
    if (g < 1) {
        return 0.0;
    }
    const double mean = 0.5 * (wheels[drivenWheels[0]].rollingRadius + wheels[drivenWheels[1]].rollingRadius);
    const double r = js::max(kMinRollingRadiusM, mean == 0.0 || std::isnan(mean) ? 0.35 : mean);
    return (speed / r) * gb.ratios[static_cast<std::size_t>(g - 1)] * gb.finalDrive * kRads2Rpm;
}

double VehiclePhysics::drivenOmega() const {
    return 0.5 * (wheels[drivenWheels[0]].omega + wheels[drivenWheels[1]].omega);
}

bool VehiclePhysics::v4DogBox() const {
    const GearBoxData& gb = config.gearbox;
    return gb.upshiftNeutralS.has_value() && gb.upshiftCutLift != std::optional<bool>(true);
}

double VehiclePhysics::v4UpshiftShare() const {
    if (!v4DogBox() || gear < 2 || sinceDownshiftS < sinceUpshiftS) {
        return 1.0;
    }
    const GearBoxData& gb = config.gearbox;
    const double fromS = js::max(gb.upshiftCutS.value_or(0.0), gb.upshiftNeutralS.value_or(0.0));
    return clampTs((sinceUpshiftS - fromS) / js::max(1e-6, v4UpshiftRampS), 0.0, 1.0);
}

int VehiclePhysics::gearForSpeed(double speedMs) const {
    const int n = static_cast<int>(config.gearbox.ratios.size());
    for (int g = 1; g <= n; ++g) {
        if (roadRpm(g, speedMs) < config.gearbox.gears.upshiftRpm) {
            return g;
        }
    }
    return n;
}

double VehiclePhysics::mgukGearClipFraction() const {
    return luts.deployVsGear.evaluate(js::max(1.0, static_cast<double>(gear)));
}

double VehiclePhysics::deliveryInput(DeliveryInput input, const VehicleInputs& inp, double speedKmh,
                                     double rpmNow) const {
    const std::array<WheelState, 4>& w = wheels;
    const bool awd = config.awd.has_value();
    const std::size_t dl = drivenWheels[0];
    const std::size_t dr = drivenWheels[1];
    switch (input) {
    case DeliveryInput::Throttle:
        return clampTs(inp.throttle, 0.0, 1.0);
    case DeliveryInput::Brake:
        return clampTs(inp.brake, 0.0, 1.0);
    case DeliveryInput::Gear:
        return static_cast<double>(gear);
    case DeliveryInput::SpeedKmh:
        return speedKmh;
    case DeliveryInput::Rpm:
        return rpmNow;
    case DeliveryInput::SlipRatioMax:
        return awd ? js::max(js::max(w[0].slipRatio, w[1].slipRatio), js::max(w[2].slipRatio, w[3].slipRatio))
                   : js::max(w[dl].slipRatio, w[dr].slipRatio);
    case DeliveryInput::SlipRatioAvg:
        return awd ? 0.25 * (w[0].slipRatio + w[1].slipRatio + w[2].slipRatio + w[3].slipRatio)
                   : 0.5 * (w[dl].slipRatio + w[dr].slipRatio);
    case DeliveryInput::LatG:
        return std::abs(telemetry.latG);
    case DeliveryInput::Steer:
        return inp.steer;
    case DeliveryInput::Oversteer:
        return (0.5 * (std::abs(w[2].slipAngleRad) + std::abs(w[3].slipAngleRad) -
                       std::abs(w[0].slipAngleRad) - std::abs(w[1].slipAngleRad))) *
               kRad2Deg;
    case DeliveryInput::FrontSlipAngleMax:
        return js::max(std::abs(w[0].slipAngleRad), std::abs(w[1].slipAngleRad)) * kRad2Deg;
    case DeliveryInput::FrontSlipAngleAvg:
        return 0.5 * (w[0].slipAngleRad + w[1].slipAngleRad) * kRad2Deg;
    case DeliveryInput::RearSlipAngleMax:
        return js::max(std::abs(w[2].slipAngleRad), std::abs(w[3].slipAngleRad)) * kRad2Deg;
    case DeliveryInput::RearSlipAngleAvg:
        return 0.5 * (w[2].slipAngleRad + w[3].slipAngleRad) * kRad2Deg;
    case DeliveryInput::RearSpeedRatio: {
        const double front = w[0].omega + w[1].omega;
        return front != 0.0 ? (w[2].omega + w[3].omega) / front : 0.0;
    }
    case DeliveryInput::None:
        return 0.0;
    }
    return 0.0;
}

double VehiclePhysics::deliveryShare(std::span<const DeliveryStage> control, std::span<const Lut> stageLuts,
                                     std::span<double> filter, const VehicleInputs& inp, double speedKmh,
                                     double rpmNow, double h) const {
    double v = 0.0;
    for (std::size_t i = 0; i < control.size(); ++i) {
        const DeliveryStage& st = control[i];
        double x = stageLuts[i].evaluate(deliveryInput(st.input, inp, speedKmh, rpmNow));
        if (st.filterS && *st.filterS > 0.0 && i < filter.size()) {
            const double prev = filter[i];
            if (std::abs(x - prev) >= kDeliveryFilterSnap) {
                x = prev + (x - prev) * (1.0 - exact::exp(-h / *st.filterS));
            }
            filter[i] = x;
        }
        v = clampTs(st.combine == DeliveryCombine::Mult ? v * x : v + x, st.min, st.max);
    }
    return clampTs(v, 0.0, 1.0);
}

double VehiclePhysics::ersRechargeLimitJ() const {
    double base = 0.0;
    if (ers2026 && ersLowGrip && ersSafetyCar) {
        return kInf;
    }
    if (ersCircuit && ers2026) {
        const F1EnergyCircuit& c = *ersCircuit;
        base = c.rechargeOutLapJ && ersOutLap && ersSession != EnergySession::Race ? *c.rechargeOutLapJ
                                                                                   : c.recharge(ersSession);
    } else {
        base = config.ers.harvestPerLapJ;
    }
    return base + extraRechargeJ;
}

double VehiclePhysics::lapRechargeLimitJ() const {
    return ersRechargeLimitJ();
}

double VehiclePhysics::ersBigCutW(const F1EnergyCircuit& c, double lapS) const {
    double step = 0.0;
    for (const BigCutStretch& w : c.bigCut) {
        if ((!w.timeTrialOnly || ersSession == EnergySession::TimeTrial) && inStretch(lapS, w.stretch)) {
            step = js::max(step, w.maxW);
        }
    }
    return step;
}

bool VehiclePhysics::ersResetSector(const F1EnergyCircuit& c, double lapS) const {
    if (ersLowGrip && ersSession == EnergySession::Race) {
        return false;
    }
    const ResetStretch* last = nullptr;
    for (const ResetStretch& w : c.reset) {
        if (w.timeTrialOnly && ersSession != EnergySession::TimeTrial) {
            continue;
        }
        if (!ersLowGrip && inStretch(lapS, w.stretch)) {
            return true;
        }
        if (last == nullptr || w.stretch.fromM > last->stretch.fromM) {
            last = &w;
        }
    }
    return ersLowGrip && last != nullptr && inStretch(lapS, last->stretch);
}

double VehiclePhysics::ersBrakeAheadM(const std::function<double(double)>& at) const {
    if (at && std::isfinite(trackProgress) && lapLengthM > 0.0) {
        return at(trackProgress * lapLengthM);
    }
    return kInf;
}

double VehiclePhysics::superclipRoomJ() const {
    const double limit = ersRechargeLimitJ();
    const double p = std::isfinite(trackProgress) ? clampTs(trackProgress, 0.0, 1.0) : 0.5;
    double reserve = 0.0;
    if (lastLapBrakeKnown) {
        const double bins = static_cast<double>(kErsLapBins);
        const double x = p * bins;
        const double b = js::min(bins - 1.0, std::floor(x));
        const auto bi = static_cast<std::size_t>(b);
        double r = lastLapBrakeHarvestJ[bi] * (1.0 - (x - b));
        for (std::size_t k = bi + 1; k < kErsLapBins; ++k) {
            r += lastLapBrakeHarvestJ[k];
        }
        reserve = r;
    } else {
        reserve = 0.78 * limit * (1.0 - p);
    }
    return js::max(0.0, limit - lapHarvestJ - reserve);
}

void VehiclePhysics::solveDrivetrain(double h, const VehicleInputs& inp,
                                     const std::array<double, 4>& tyreTorque,
                                     const std::array<double, 4>& rimDamping,
                                     const std::function<double(double)>& brakeAhead) {
    const double omegaAtStart = engineOmega;
    const double ratio = totalRatio();
    const double rpmNow = rpm();
    const double omegaE = js::max(50.0, engineOmega);
    const bool manualClutch = !autoClutch && !autoShift;
    const double idleRpm = config.engine.idleRpm;
    const double stallRpm = stallSpeedRpm(idleRpm);
    const double idleOmega = idleRpm * kRpm2Rads;
    const double stallOmega = stallRpm * kRpm2Rads;
    const double axleOmega = drivenOmega();
    const double wheelSideRpm = std::abs(axleOmega * ratio) * kRads2Rpm;
    const double wheelSideForwardRpm = axleOmega * ratio * kRads2Rpm;
    if (!manualClutch) {
        engineOmega = stall.recoverIfAuto(engineOmega, idleOmega);
    }
    if (config.ers.pitLaneElectric) {
        const PitLaneElectric pitEv = *config.ers.pitLaneElectric;
        std::size_t onPit = 0;
        for (const WheelState& w : wheels) {
            onPit += w.ground.surface == Surface::PitLane ? 1 : 0;
        }
        const double kmhNow = velocity.length() * 3.6;
        if (onPit < 2) {
            pitEvFired = false;
        }
        const double maxCharge = js::max(1.0, config.ers.ersMaxCharge);
        if (electricOnly) {
            const double accel = std::abs(kmhNow - pitEvPrevKmh) / 3.6 / js::max(1e-6, h);
            pitEvSteadyS = kmhNow >= pitEv.cruiseKmh && accel < 0.6 ? pitEvSteadyS + h : 0.0;
            const double soc = ersEnergyJ / maxCharge;
            if (pitEvSteadyS >= pitEv.cruiseS || kmhNow > pitEv.maxKmh || soc <= pitEv.minSoc) {
                pitEvFired = true;
            }
        }
        pitEvPrevKmh = kmhNow;
        const double soc = ersEnergyJ / maxCharge;
        const bool wasElectric = electricOnly;
        electricOnly = (wasElectric || kmhNow < pitEv.cruiseKmh) && onPit >= 2 && gear >= 0 &&
                       !manualClutch && !stall.stalled() && !pitEvFired && soc > pitEv.minSoc &&
                       kmhNow <= pitEv.maxKmh;
        if (!electricOnly) {
            pitEvSteadyS = 0.0;
        }
        if (wasElectric && !electricOnly && engineOmega < idleOmega) {
            engineOmega = idleOmega;
        }
    } else {
        electricOnly =
            config.electricDrive && config.electricDrive->electricOnly == std::optional<bool>(true);
    }
    if (!manualClutch && !electricOnly && engineOmega < stallOmega) {
        engineOmega = idleOmega;
    }
    double engage = 0.0;
    {
        const ClutchData& cl = config.clutch;
        const GearBoxData& gb = config.gearbox;
        if (gear != 0) {
            if (manualClutch) {
                engage = clutchPedalEngagement(inp.clutch.value_or(0.0));
                if (cl.antiStall == std::optional<bool>(true) && wheelSideForwardRpm < idleRpm) {
                    const double pedal = clampTs(inp.throttle / 0.05, 0.0, 1.0);
                    const double turning = smoothstepAt(wheelSideForwardRpm, 0.7 * idleRpm, idleRpm);
                    const double revs = smoothstepAt(rpmNow, stallRpm, 0.5 * (stallRpm + idleRpm));
                    engage *= js::max(turning, js::min(pedal, revs));
                }
            } else {
                double biteRpm = cl.biteRpm;
                if (cl.launchRpm && std::abs(gear) == 1) {
                    const double launch = clampTs((inp.throttle - 0.2) / 0.6, 0.0, 1.0);
                    biteRpm += launch * js::max(0.0, *cl.launchRpm - cl.lockRpm);
                }
                const double lockRpm = biteRpm + (cl.lockRpm - cl.biteRpm);
                const double t = clampTs((autoClutchRpm(rpmNow) - biteRpm) / (lockRpm - biteRpm), 0.0, 1.0);
                engage = wheelSideForwardRpm >= lockRpm ? 1.0 : t * t * (3.0 - 2.0 * t);
                if (wheelSideForwardRpm < idleRpm) {
                    const double pedal = clampTs(inp.throttle / 0.05, 0.0, 1.0);
                    const double turning = smoothstepAt(wheelSideForwardRpm, 0.7 * idleRpm, idleRpm);
                    engage *= js::max(pedal, turning);
                }
                if (inp.clutch) {
                    engage = js::min(engage, clampTs(1.0 - *inp.clutch, 0.0, 1.0));
                }
            }
            if (gb.upshiftNeutralS && sinceUpshiftS < *gb.upshiftNeutralS) {
                engage = 0.0;
            } else if (electricOnly) {
                engage = 1.0;
            }
            std::optional<std::array<double, 2>> clutchS = v4UpshiftClutchS;
            if (!clutchS && gb.upshiftClutch) {
                clutchS = std::array<double, 2>{gb.upshiftClutch->releaseS, gb.upshiftClutch->homeS};
            }
            if (clutchS && !electricOnly && sinceUpshiftS < (*clutchS)[1]) {
                const double releaseS = (*clutchS)[0];
                const double homeS = (*clutchS)[1];
                engage = js::min(
                    engage, clampTs((sinceUpshiftS - releaseS) / js::max(1e-6, homeS - releaseS), 0.0, 1.0));
            }
        }
    }
    if (manualClutch) {
        StallStepInput si;
        si.dt = h;
        si.inGear = gear != 0;
        si.engage = engage;
        si.clutchPedal = inp.clutch.value_or(0.0);
        si.throttle = inp.throttle;
        si.engineOmega = engineOmega;
        si.wheelSideForwardOmega = axleOmega * ratio;
        si.idleOmega = idleOmega;
        si.stallOmega = stallOmega;
        engineOmega = stall.step(si);
    }
    const bool stalled = stall.stalled();
    const double redlineRpm = config.gearbox.gears.redlineRpm;
    const double limiterBandRpm = kRevLimiterBand * redlineRpm;
    const double limiterShare = clampTs((redlineRpm - rpmNow) / limiterBandRpm, 0.0, 1.0);
    const double limiterOverrun = clampTs((rpmNow - redlineRpm) / limiterBandRpm, 0.0, 1.0);
    if (limiterShare < 1.0) {
        limiterTimer = config.engine.limiterCutS;
    }
    const double mapIdx = clampTs(js::round(engineMap), 1.0, 5.0);
    const double engineMapTorqueScale =
        std::isnan(mapIdx) ? 1.0 : kEngineMapTorqueScale[static_cast<std::size_t>(mapIdx) - 1];
    const double wetPedalBlend =
        js::max(config.engine.wetPedalMap == std::optional<bool>(true) ? wetness : 0.0,
                mapIdx >= 4.0 ? (mapIdx - 3.0) * 0.35 : 0.0);
    const double lowGearWetExp =
        gear >= 1 && gear <= 4 ? static_cast<double>(5 - gear) * 0.065 * wetPedalBlend : 0.0;
    const double baseExp = (mapIdx >= 3.0 ? 1.0 + (mapIdx - 2.0) * 0.12 : 1.0) + lowGearWetExp;
    const double rawThrottle = baseExp > 1.0 ? jsPow(inp.throttle, baseExp) : inp.throttle;
    double plate = luts.throttle.evaluate(rawThrottle);
    const std::optional<Downshift> dn = config.gearbox.downshift;
    const double waitS = v4Drive.revMatch ? kRevMatchMaxS : 0.0;
    const bool downshifting =
        dn && sinceDownshiftS < dn->clutchHomeS + waitS && sinceDownshiftS < sinceUpshiftS;
    v4Drive.revMatch = v4Drive.revMatch && downshifting;
    if (dn && downshifting && dn->blip &&
        sinceDownshiftS < js::max(dn->neutralS, dn->clutchReleaseS) + waitS && !stalled) {
        const DownshiftBlip& blip = *dn->blip;
        const double wanted = js::min(std::abs(axleOmega * ratio) * kRads2Rpm, redlineRpm);
        const EngineData& eng = config.engine;
        const double emptiesS =
            (eng.torqueResponseS ? eng.torqueResponseS->fall : 0.0) + 60.0 / js::max(rpmNow, idleRpm);
        const double stillGains =
            ((icePlate * luts.power.evaluate(rpmNow) * 1000.0) / omegaE / eng.inertia) * emptiesS * kRads2Rpm;
        const double from = js::max(dn->neutralS, dn->clutchReleaseS);
        const bool isShort =
            v4Drive.revMatch && sinceDownshiftS >= from && rpmNow < (1.0 - kRevMatchNear) * wanted;
        if (rpmNow + stillGains < wanted || isShort) {
            const double level = v4Drive.revMatch ? 1.0 : blip.level;
            plate = js::max(plate, level * js::min(1.0, sinceDownshiftS / js::max(1e-6, blip.riseS)));
        }
    }
    if (config.engine.torqueResponseS) {
        const TorqueResponse resp = *config.engine.torqueResponseS;
        const double tau = (plate > icePlate ? resp.rise : resp.fall) + 60.0 / js::max(rpmNow, idleRpm);
        icePlate += (plate - icePlate) * js::min(1.0, h / tau);
    } else {
        icePlate = plate;
    }
    if (stalled) {
        icePlate = 0.0;
        plate = 0.0;
    } else {
        const double idleScale = manualClutch ? smoothstepAt(rpmNow, stallRpm, idleRpm * 0.75) : 1.0;
        const double idleFloor = clampTs((idleRpm + 200.0 - rpmNow) / 800.0, 0.0, 0.15) * idleScale;
        plate = js::max(icePlate, idleFloor);
    }
    const std::optional<double> gbUpshiftCutS = config.gearbox.upshiftCutS;
    const bool shiftCut = gbUpshiftCutS && sinceUpshiftS < *gbUpshiftCutS;
    if (shiftCut && config.gearbox.upshiftCutLift == std::optional<bool>(true)) {
        plate = 0.0;
    }
    const double totalCut = shiftCut ? 1.0 : clampTs(1.0 - inp.ignitionCut.value_or(1.0), 0.0, 1.0);
    const bool sparkFirst = config.ers.ersMaxDeploy > 0.0 && config.engine.outputPowerCap.has_value();
    double sparkShare = 1.0 - totalCut;
    double motorShare = 1.0 - totalCut;
    if (sparkFirst && !shiftCut && totalCut > 0.0) {
        const double iceNm = js::max(0.0, lastIceDriveNm);
        const double motorNm = js::max(0.0, lastMotorDriveNm);
        const double f =
            iceNm + motorNm > 1.0 ? js::min(kSparkFirstMaxMotorShare, motorNm / (iceNm + motorNm)) : 0.0;
        sparkShare = js::max(0.0, 1.0 - totalCut / (1.0 - f));
        motorShare = totalCut <= 1.0 - f ? 1.0 : js::max(0.0, (1.0 - totalCut) / js::max(1e-6, f));
    }
    if (config.ers.mguDemandFilter) {
        const MguDemandFilter mguFilter = *config.ers.mguDemandFilter;
        const bool slow = inp.throttle > 0.1 && inp.brake < 0.02 && !shiftCut && shiftTimer <= 0.0 &&
                          velocity.length() * 3.6 < mguFilter.belowKmh &&
                          lastIceDriveNm + lastMotorDriveNm > 0.0;
        mguShareFiltered = slow ? mguShareFiltered + (motorShare - mguShareFiltered) *
                                                         (1.0 - exact::exp(-2.0 * kPi * mguFilter.maxHz * h))
                                : motorShare;
        motorShare = mguShareFiltered;
    }
    const double back = v4UpshiftShare();
    sparkShare = js::min(sparkShare, back);
    motorShare = js::min(motorShare, back);
    double boostShare = 1.0;
    double lagShare = 0.0;
    if (config.engine.turbo && turbocharged) {
        const TurboData& turbo = *config.engine.turbo;
        const double wgScale = clampTs(turboWastegateScale, 0.4, 1.0);
        const double wgCap = turbo.maxBoost * wgScale;
        static const std::vector<TurboData> kNone;
        const std::vector<TurboData>& extra = config.engine.extraTurbos ? *config.engine.extraTurbos : kNone;
        const bool boostLaw = turbo.throttleInBoostLaw == std::optional<bool>(true);
        if (!extra.empty()) {
            if (boostLaw) {
                double fullBoost = turboSteadyBoost(turbo, rpmNow);
                const double asked0 = js::min(wgCap, turboBoostAsked(turbo, rpmNow, plate));
                double askedBoost = asked0;
                double liveBoost = js::min(turboBoost, asked0);
                for (std::size_t i = 0; i < extra.size(); ++i) {
                    const TurboData& et = extra[i];
                    fullBoost += turboSteadyBoost(et, rpmNow);
                    const double askedI = js::min(et.maxBoost * wgScale, turboBoostAsked(et, rpmNow, plate));
                    askedBoost += askedI;
                    liveBoost += js::min(extraTurboBoosts[i], askedI);
                }
                const double full = 1.0 + fullBoost;
                boostShare = (1.0 + liveBoost) / full;
                lagShare = js::max(0.0, askedBoost - liveBoost) / full;
            } else {
                double fullSteady = turboSteadyBoost(turbo, rpmNow);
                const double target0 = js::min(wgCap, fullSteady * plate);
                double targetBoost = target0;
                double liveBoost = js::min(turboBoost, target0);
                for (std::size_t i = 0; i < extra.size(); ++i) {
                    const TurboData& et = extra[i];
                    const double steadyI = turboSteadyBoost(et, rpmNow);
                    fullSteady += steadyI;
                    const double targetI = js::min(et.maxBoost * wgScale, steadyI * plate);
                    targetBoost += targetI;
                    liveBoost += js::min(extraTurboBoosts[i], targetI);
                }
                boostShare = js::min(1.0, (1.0 + liveBoost) / (1.0 + fullSteady * plate));
                lagShare = js::max(0.0, targetBoost - liveBoost) / (1.0 + fullSteady * plate);
            }
        } else if (boostLaw) {
            const double full = 1.0 + turboSteadyBoost(turbo, rpmNow);
            const double asked = js::min(wgCap, turboBoostAsked(turbo, rpmNow, plate));
            boostShare = (1.0 + js::min(turboBoost, asked)) / full;
            lagShare = js::max(0.0, asked - turboBoost) / full;
        } else {
            const double fullSteady = turboSteadyBoost(turbo, rpmNow);
            const double target = js::min(wgCap, fullSteady * plate);
            boostShare = js::min(1.0, (1.0 + js::min(turboBoost, target)) / (1.0 + fullSteady * plate));
            lagShare = js::max(0.0, target - turboBoost) / (1.0 + fullSteady * plate);
        }
    }
    double airShare = 1.0;
    if (config.engine.airDensitySensitivity) {
        const double s = *config.engine.airDensitySensitivity;
        if (s != 0.0 && !std::isnan(s)) {
            airShare = 1.0 + s * (airDensity / config.aero.airDensity - 1.0);
        }
    }
    double ramShare = 1.0;
    if (config.engine.ramAirGainPerKpa) {
        const double g = *config.engine.ramAirGainPerKpa;
        if (g != 0.0 && !std::isnan(g)) {
            Vec3 air = velocity;
            air.sub(windWorld);
            const double vAir = js::max(0.0, air.dot(ez));
            ramShare = 1.0 + g * ((0.5 * airDensity * vAir * vAir) / 1000.0);
        }
    }
    const double lugScale = stalled                             ? 0.0
                            : manualClutch && rpmNow < stallRpm ? clampTs(rpmNow / stallRpm, 0.0, 1.0)
                                                                : 1.0;
    const double gearTorqueScale =
        luts.torqueByGear && gear > 0 ? luts.torqueByGear->evaluate(static_cast<double>(gear)) : 1.0;
    const double tCombustionMax = (limiterShare * lugScale * gearTorqueScale * luts.power.evaluate(rpmNow) *
                                   engineMapTorqueScale * airShare * ramShare * coolantDerate() * 1000.0) /
                                  omegaE;
    const double tCombustionFull = plate * tCombustionMax;
    const double tCombustion = tCombustionFull * sparkShare;
    const double coastSpinScale = stalled ? clampTs(engineOmega / 30.0, 0.0, 1.0) : 1.0;
    const PerformanceModeData& mode = config.performanceModes.get(performanceMode);
    const double coastNm = luts.coast.evaluate(rpmNow);
    const double tCoast = js::max(1.0 - plate, limiterOverrun) * coastNm * mode.coastTorqueScale *
                          engineBrakingScale * coastSpinScale;
    double unfiredNm = 0.0;
    if (v4DogBox()) {
        const double overrunNm = (js::max(1.0 - plate, limiterOverrun) - (1.0 - plate)) * coastNm;
        unfiredNm =
            js::max(0.0, plate * openThrottleDragNm(coastNm, v4EngineSizeL) - overrunNm) * coastSpinScale;
    }
    double tIce = tCombustion * boostShare - tCoast - unfiredNm * (1.0 - limiterShare * sparkShare);
    double tIceUncut = tCombustionFull * boostShare - tCoast - unfiredNm * (1.0 - limiterShare);
    double turboDeficit = tCombustion * lagShare;
    const double shiftTorqueFraction = config.gearbox.shiftTorqueFraction;
    if (shiftTimer > 0.0 && tIce > 0.0 && !downshifting) {
        tIce *= shiftTorqueFraction;
        turboDeficit *= shiftTorqueFraction;
    }
    if (shiftTimer > 0.0 && tIceUncut > 0.0 && !downshifting) {
        tIceUncut *= shiftTorqueFraction;
    }
    if (tIce > 0.0) {
        tIce *= powerMult();
    }
    if (tIceUncut > 0.0) {
        tIceUncut *= powerMult();
    }
    if (electricOnly) {
        tIce = 0.0;
        tIceUncut = 0.0;
        turboDeficit = 0.0;
    }
    if (dn && gear != 0 && downshifting) {
        const double from = js::max(dn->neutralS, dn->clutchReleaseS);
        if (sinceDownshiftS >= from &&
            std::abs(rpmNow - wheelSideRpm) < kRevMatchNear * js::max(rpmNow, wheelSideRpm)) {
            sinceDownshiftS = js::max(sinceDownshiftS, dn->clutchHomeS);
            v4Drive.revMatch = false;
        } else {
            const double late = sinceDownshiftS - from - waitS;
            const double home = late < 0.0 ? 0.0 : late / js::max(1e-6, dn->clutchHomeS - from);
            engage = js::min(engage, home);
        }
    }
    clutchEngagement = engage;
    clutchSlipNorm =
        gear != 0 && engage > 0.02 && engage < 0.99
            ? clampTs(std::abs(engineOmega - axleOmega * ratio) / js::max(50.0, idleRpm * kRpm2Rads), 0.0,
                      1.0)
            : 0.0;
    double clutchCap = config.clutch.maxTorqueNm * engage;
    if (v4Drive.upshiftSlips && v4UpshiftClutchNm) {
        const double nm = *v4UpshiftClutchNm;
        const bool between =
            config.gearbox.upshiftNeutralS && sinceUpshiftS < *config.gearbox.upshiftNeutralS;
        if (!between && rpmNow <= (1.0 + kRevMatchNear) * wheelSideRpm) {
            v4Drive.upshiftSlips = false;
        } else {
            clutchCap = js::min(clutchCap, nm);
        }
    }
    const double ersMaxCharge = config.ers.ersMaxCharge;
    const double soc = ersEnergyJ / ersMaxCharge;
    const double speedKmh = velocity.length() * 3.6;
    const bool topGear = gear >= 0 && static_cast<std::size_t>(gear) == config.gearbox.ratios.size();
    const bool f12025 = config.ers.regulations == std::optional<ErsRegulations>(ErsRegulations::Rules2025);
    const double lockoutKmh = config.ers.standingStartLockoutKmh.value_or(0.0);
    if (lockoutKmh > 0.0) {
        if (speedKmh >= lockoutKmh) {
            standingStartLockout = false;
        } else if (speedKmh < 1.5 && inp.brake > 0.2) {
            standingStartLockout = true;
        }
    }
    double pK = 0.0;
    bool deployAllowed = false;
    double liftW = 0.0;
    bool ersStepped = false;
    double brakeWantW = 0.0;
    const std::optional<LiftHarvestEveryGear> everyGear = config.ers.liftHarvestEveryGear;
    const bool coupled = engage > 0.9 && gear > 0 && !stalled;
    double pMguH = 0.0;
    if (config.ers.mguH && luts.mguHHarvest && coupled && !shiftCut && limiterTimer <= 0.0 && plate > 0.15) {
        pMguH = config.ers.mguH->maxHarvestW * luts.mguHHarvest->evaluate(rpmNow) *
                clampTs((plate - 0.15) / 0.85, 0.0, 1.0);
    }
    mguHPowerW = pMguH;
    const bool hasEd = config.electricDrive.has_value();
    const std::size_t mi = modeIndex(performanceMode);
    const double gearF = static_cast<double>(gear);
    if (coupled && !hasEd) {
        const ErsData& ers = config.ers;
        if (everyGear && inp.throttle < ers.liftThrottle) {
            liftW = ers.topGearLiftHarvestW * mode.liftHarvestScale * (1.0 - inp.throttle / ers.liftThrottle);
        }
        const EnduranceHybridDialsData* dials = config.hybridDials ? &*config.hybridDials : nullptr;
        if (inp.brake > 0.05) {
            const double harvestCapW = regenKw ? js::min(ers.maxHarvestW, *regenKw * 1000.0)
                                               : ers.maxHarvestW * mode.brakeHarvestScale;
            pK = -harvestCapW * js::min(1.0, inp.brake * 3.0);
            brakeWantW = -pK;
        } else if (electricOnly) {
            if (inp.throttle > 0.02 && ersEnergyJ > 0.0) {
                deployAllowed = true;
                pK = ers.ersMaxDeploy * inp.throttle;
            }
        } else if (dials != nullptr && motorDeployKw) {
            const double mdk = *motorDeployKw;
            if (inp.throttle > 0.05 && speedKmh >= dials->minDeploySpeedKmh && ersEnergyJ > 0.0 &&
                mdk > 0.0) {
                deployAllowed = true;
                pK = js::min(ers.ersMaxDeploy, mdk * 1000.0) * luts.deployVsGear.evaluate(gearF) *
                     inp.throttle;
            }
        } else if (liftW > 0.0) {
            pK = -liftW;
        } else if (!everyGear && topGear && inp.throttle < ers.liftThrottle) {
            pK = -ers.topGearLiftHarvestW * mode.liftHarvestScale;
        } else if (topGear && inp.throttle > 0.95 && mode.topGearClipHarvestW > 0.0) {
            pK = -mode.topGearClipHarvestW;
        } else if (inp.throttle > 0.05 && inp.throttle < 0.9 && mode.partThrottleHarvestW > 0.0 &&
                   !(ers2026 && ersBoost && !ersLowGrip)) {
            pK = -mode.partThrottleHarvestW;
        } else if (ers2026 && ers.runUp == std::optional<ErsRunUp>(ErsRunUp::Idle) && ersRunUpFromM &&
                   std::isfinite(trackProgress) && trackProgress * lapLengthM >= *ersRunUpFromM) {
        } else if (ers2026 && inp.throttle > 0.05) {
            const std::optional<ManagementLuts>& em = luts.management[mi];
            const double socN = clampTs(soc, 0.0, 1.0);
            const F1EnergyCircuit* circuit = ersCircuit ? &*ersCircuit : nullptr;
            const double lapS =
                std::isfinite(trackProgress) && lapLengthM > 0.0 ? trackProgress * lapLengthM : -1.0;
            const double bigCutW = circuit != nullptr && lapS >= 0.0 ? ersBigCutW(*circuit, lapS) : 0.0;
            const double boostDeployFrac = ersBoost && !ersLowGrip ? 1.0 : mode.deployFraction;
            const bool race = ersSession == EnergySession::Race;
            const double minCutW = race && ersLowGrip && bigCutW > 0.0 ? kLowGripMinCutW : 0.0;
            ErsStepInput input;
            input.h = h;
            input.speedKmh = speedKmh;
            input.throttle = inp.throttle;
            input.shifting = shiftCut || shiftTimer > 0.0;
            input.soc = soc;
            input.overtake = ersOvertake;
            input.overtakeShare = ersOvertakeShare;
            input.boost = ersBoost;
            input.boostCapped = race;
            input.boostHoldOnly = ersLowGrip;
            input.curves = circuit != nullptr ? circuit->curves : ErsCurveSet::Base;
            bool alt1 = false;
            if (circuit != nullptr && race && lapS >= 0.0) {
                for (const LapStretch& w : circuit->alt1) {
                    if (inStretch(lapS, w)) {
                        alt1 = true;
                        break;
                    }
                }
            }
            input.alt1Sector = alt1;
            input.cutStepW = js::max(kF12026Ers.limitStepW, bigCutW);
            input.cutRateWps = circuit != nullptr ? circuit->cutRateWps : kF12026Ers.limitRateWps;
            input.resetSector = circuit != nullptr && lapS >= 0.0 && ersResetSector(*circuit, lapS);
            input.share = boostDeployFrac * luts.deployVsSpeed[mi].evaluate(speedKmh) *
                          luts.deployVsGear.evaluate(gearF);
            input.fillShare = boostDeployFrac * luts.deployVsGear.evaluate(gearF);
            input.valueSPerMj = ersValueSPerMj(speedKmh / 3.6, ersBrakeAheadM(brakeAhead), totalMassKg);
            input.deployAboveSPerMj =
                em ? em->deployAbove.evaluate(socN) : std::numeric_limits<double>::quiet_NaN();
            input.superclipBelowSPerMj = em ? em->superclipBelow.evaluate(socN) : 0.0;
            input.superclipRoomJ = superclipRoomJ();
            input.slowBelowKmh = circuit != nullptr && lapS >= 0.0 ? circuit->speedThresholdKmh(lapS)
                                                                   : kF12026Ers.limitFreeBelowKmh;
            input.minCutW = minCutW;
            input.demandRampsThroughShift = true;
            const double deployEff = ers.deployEfficiency;
            const double harvestEff = ers.harvestEfficiency;
            Ers2026Control& e26 = *ers2026;
            const double dc = e26.step(input);
            ersStepped = true;
            deployAllowed = e26.fillCeilingW > 0.0;
            if (dc > 0.0) {
                pK = dc * deployEff;
            } else if (dc < 0.0) {
                pK = dc / harvestEff;
            }
        } else if (f12025 && inp.throttle > 0.05 && !standingStartLockout && mode.deployFraction > 0.0) {
            const bool esCanDeploy = soc > mode.socFloor && lapDeployJ < ers.deployPerLapJ;
            const double wantK = ers.ersMaxDeploy * mode.deployFraction *
                                 luts.deployVsSpeed[mi].evaluate(speedKmh) *
                                 luts.deployVsGear.evaluate(gearF) * inp.throttle;
            if (esCanDeploy) {
                deployAllowed = true;
                pK = wantK;
            } else if (pMguH > 0.0) {
                deployAllowed = true;
                pK = js::min(wantK, pMguH * ers.deployEfficiency);
            }
        } else if (!f12025 && inp.throttle > 0.05 && !standingStartLockout && soc > mode.socFloor &&
                   lapDeployJ < ers.deployPerLapJ) {
            deployAllowed = mode.deployFraction > 0.0;
            pK = ers.ersMaxDeploy * mode.deployFraction * luts.deployVsSpeed[mi].evaluate(speedKmh) *
                 luts.deployVsGear.evaluate(gearF) * inp.throttle;
        }
        if (pK < 0.0 && wetness > 0.0) {
            const double clip = wetClip(wetness, telemetry.latG);
            pK *= clip;
            liftW *= clip;
        }
        if (pK < 0.0 && (soc >= 1.0 || lapHarvestJ >= ersRechargeLimitJ())) {
            pK = 0.0;
            liftW = 0.0;
        }
    }
    if (!ersStepped && ers2026) {
        ers2026->release();
    }
    const bool byWire = config.brakes.brakeByWire != std::optional<bool>(false);
    const double migAmount = liveBrakeMigrationAmount;
    const double migRampStart = config.brakes.migration ? config.brakes.migration->rampStart : 0.0;
    const double migExponent =
        config.brakes.migration ? config.brakes.migration->exponent.value_or(1.0) : 1.0;
    const double baseBias = brakeBias();
    dynamicBrakeBias =
        byWire || migAmount > 0.0
            ? computeDynamicBrakeMigration(baseBias, inp.brake, migAmount, migRampStart, migExponent)
            : baseBias;
    const double bias = dynamicBrakeBias;
    const double gbEfficiency = config.gearbox.efficiency;
    const double brMaxTorqueNm = config.brakes.maxTorqueNm;
    const std::size_t dl = drivenWheels[0];
    const std::size_t dr = drivenWheels[1];
    double harvestHold = 1.0;
    if (inp.brakeWheelScale && byWire && inp.brake > 0.05) {
        const std::array<double, 4>& s = *inp.brakeWheelScale;
        harvestHold =
            absHold(inp.brake, {s[dl], s[dr]}, {wheels[dl].brakePressure, wheels[dr].brakePressure});
    }
    double tK = 0.0;
    const double kOmega = ers2026 ? omegaE + js::max(0.0, ersOmegaStep) : omegaE;
    if (pK > 0.0) {
        tK = js::min(pK / kOmega, luts.mgukDeploy.evaluate(rpmNow)) * motorShare;
    } else if (pK < 0.0) {
        double cap = luts.mgukHarvest.evaluate(rpmNow);
        if (inp.brake > 0.05 && byWire && ratio != 0.0) {
            const double rearDemand = 2.0 * inp.brake * brMaxTorqueNm * (1.0 - bias) * harvestHold;
            cap = js::min(cap,
                          js::max(0.0, rearDemand / (std::abs(ratio) * gbEfficiency) - js::max(0.0, -tIce)));
        }
        tK = -js::min(-pK / omegaE, cap);
        if (everyGear && liftW > 0.0 && ratio != 0.0) {
            const double lift = js::min(js::min(liftW / omegaE, luts.mgukHarvest.evaluate(rpmNow)),
                                        everyGear->maxAxleTorqueNm / std::abs(ratio)) *
                                harvestHold;
            tK = inp.brake > 0.05 ? js::min(tK, -lift) : -lift;
        }
    }
    double edHeld = 0.0;
    bool hasEdAxle = false;
    bool hasAcct = false;
    double acRecovery = 0.0;
    double acDrain = 0.0;
    double acAxleShare = 0.0;
    double edDeployNm = 0.0;
    double edGenNm = 0.0;
    if (config.electricDrive) {
        const ElectricDriveData& ed = *config.electricDrive;
        const ElectricDriveMode* edMode = electricDriveMode < ed.modes.size() ? &ed.modes[electricDriveMode]
                                          : ed.modes.empty()                  ? nullptr
                                                                              : &ed.modes.front();
        hasEdAxle = edMode != nullptr && edMode->axle.has_value();
        const ElectricDriveAccounting* acct = ed.accounting ? &*ed.accounting : nullptr;
        hasAcct = acct != nullptr;
        acRecovery = acct != nullptr ? clampTs(acct->recovery.value_or(kAcRecovery), 0.0, 1.0) : 0.0;
        const double edSoc = ersEnergyJ / ersMaxCharge;
        const double engineChargeW = edMode != nullptr ? edMode->engineChargeW.value_or(0.0) : 0.0;
        const double holdCharge =
            edMode != nullptr ? edMode->holdCharge.value_or(kEdHoldCharge) : kEdHoldCharge;
        const double hold = engineChargeW > 0.0 ? holdCharge : 0.0;
        const double sustain =
            hold > 0.0 ? clampTs((edSoc - (hold - kEdHoldBand)) / kEdHoldBand, 0.0, 1.0) : 1.0;
        const bool inRation = !ed.deployPerLapJ || lapDeployJ < *ed.deployPerLapJ;
        edHeld = clampTs(edSoc / kEAxleFadeCharge, 0.0, 1.0) * sustain * (inRation ? 1.0 : 0.0);
        const DeliveryLuts& dLuts =
            electricDriveMode < deliveryLuts.size() ? deliveryLuts[electricDriveMode] : deliveryLuts.front();
        const bool coupledEd = engage > 0.9 && gear != 0 && !stalled;
        const bool canCharge = edMode != nullptr && engineChargeW > 0.0 && !electricOnly && edSoc < 1.0 &&
                               inp.throttle > 0.05 && inp.throttle < 0.95 && inp.brake <= 0.05 &&
                               omegaE > 1.0;
        const bool chargeFirst = canCharge && edSoc < holdCharge;
        if (acct != nullptr && edMode != nullptr) {
            const bool button = acct->buttonOverride == std::optional<bool>(true) && electricDriveButton;
            std::array<double, 16> crankF = crankDeliveryFilter;
            std::array<double, 16> axleF = axleDeliveryFilter;
            const double uCrank =
                edMode->crank ? deliveryShare(*edMode->crank, dLuts.crank, crankF, inp, speedKmh, rpmNow, h)
                              : 0.0;
            const double uAxle =
                edMode->axle ? deliveryShare(*edMode->axle, dLuts.axle, axleF, inp, speedKmh, rpmNow, h)
                             : 0.0;
            double u = button ? 1.0 : uCrank;
            double uF = button ? 1.0 : uAxle;
            if (edSoc <= 0.0 || !inRation || electricDrivePitLimited || chargeFirst) {
                u = 0.0;
                uF = 0.0;
            }
            if (gear <= 0 || limiterOverrun >= 1.0 || !coupledEd) {
                u = 0.0;
            }
            if (gear <= 0 || !luts.eAxle) {
                uF = 0.0;
            }
            u *= sustain;
            uF *= sustain;
            double axlePart = 0.0;
            if (acct->axleDischargeS) {
                const double d = *acct->axleDischargeS;
                if (d != 0.0 && !std::isnan(d)) {
                    axlePart = uF / d;
                }
            }
            const double need = (u / js::max(1e-6, acct->crankDischargeS) + axlePart) * h;
            if (need > edSoc && need > 0.0) {
                const double k = js::max(0.0, edSoc) / need;
                u *= k;
                uF *= k;
            }
            acDrain = js::min(need, js::max(0.0, edSoc));
            acAxleShare = uF;
            edDeployNm = u * js::max(0.0, luts.mgukDeploy.evaluate(rpmNow)) * motorShare;
            tK = edDeployNm;
            if (edSoc < 1.0 && gear != 0 && rpmNow > idleRpm) {
                tK -= (1.0 - plate) * js::max(0.0, luts.mgukHarvest.evaluate(rpmNow)) * engage * acRecovery;
            }
            if (canCharge && u <= 0.0) {
                const double room = js::max(0.0, (1.0 - plate) * tCombustionMax * boostShare);
                const double genNm = js::min(
                    js::min(engineChargeW / omegaE, js::max(0.0, luts.mgukDeploy.evaluate(rpmNow))), room);
                if (genNm > 0.0) {
                    tIce += genNm;
                    tIceUncut += genNm;
                    tK -= genNm;
                    edGenNm = genNm;
                }
            }
            crankDeliveryFilter = crankF;
            axleDeliveryFilter = axleF;
        } else if (edMode != nullptr && coupledEd) {
            std::array<double, 16> crankF = crankDeliveryFilter;
            const double share =
                edMode->crank && inp.throttle > 0.0
                    ? deliveryShare(*edMode->crank, dLuts.crank, crankF, inp, speedKmh, rpmNow, h)
                    : 0.0;
            crankDeliveryFilter = crankF;
            if (share > 0.0 && !chargeFirst) {
                tK = share * js::max(0.0, luts.mgukDeploy.evaluate(rpmNow)) * edHeld * motorShare;
                edDeployNm = tK;
            } else if (inp.throttle <= 0.05 && inp.brake <= 0.05 && edSoc < 1.0) {
                tK = -js::max(0.0, luts.mgukHarvest.evaluate(rpmNow));
            } else if (canCharge) {
                const double room = js::max(0.0, (1.0 - plate) * tCombustionMax * boostShare);
                const double genNm = js::min(
                    js::min(engineChargeW / omegaE, js::max(0.0, luts.mgukDeploy.evaluate(rpmNow))), room);
                if (genNm > 0.0) {
                    tIce += genNm;
                    tIceUncut += genNm;
                    tK = -genNm;
                }
            }
        }
    }
    iceArbPlate = icePlate;
    if (ers2026 && !hasEd && coupled && !shiftCut && shiftTimer <= 0.0 && !downshifting &&
        limiterTimer <= 0.0 && sparkShare >= 0.99 && !(ersBoost && !ersLowGrip) && soc < 0.99 &&
        lapHarvestJ < ersRechargeLimitJ() && rpmNow > idleRpm + 800.0) {
        const ErsData& ers = config.ers;
        double arbWeight = 0.0;
        const double socNeed = 1.0 - smoothstepAt(soc, 0.7, 0.92);
        if (inp.brake > 0.05) {
            arbWeight = 0.85 * socNeed * smoothstepAt(rpmNow, idleRpm + 800.0, 7500.0);
        } else if (inp.throttle > 0.05 && inp.throttle < kDeployThrottleStart && pK >= 0.0 &&
                   !(topGear && inp.throttle < ers.liftThrottle)) {
            arbWeight = 0.9 * socNeed * smoothstepAt(inp.throttle, 0.05, 0.15) *
                        (1.0 - smoothstepAt(inp.throttle, 0.45, kDeployThrottleStart));
        } else if (inp.throttle > 0.05 && inp.throttle < 0.9 && mode.partThrottleHarvestW > 0.0 && pK < 0.0) {
            arbWeight =
                smoothstepAt(inp.throttle, 0.05, 0.15) * (1.0 - smoothstepAt(inp.throttle, 0.75, 0.9));
        }
        if (arbWeight > 0.0) {
            const double wetScale = wetness > 0.0 ? wetClip(wetness, telemetry.latG) : 1.0;
            const double mgukMaxNm = luts.mgukHarvest.evaluate(rpmNow) * wetScale;
            const double mgukHeadroomNm = js::max(0.0, mgukMaxNm - js::max(0.0, -tK));
            const double arbBudgetJ = std::isfinite(trackProgress) && lapLengthM > 0.0
                                          ? superclipRoomJ()
                                          : js::max(0.0, ersRechargeLimitJ() - lapHarvestJ);
            const double eRoomJ = js::min(ers.ersMaxCharge - ersEnergyJ, arbBudgetJ);
            const double roomMaxNm = eRoomJ / js::max(1e-6, ers.harvestEfficiency * h * omegaE);
            const double roomHeadroomNm = js::max(0.0, roomMaxNm - js::max(0.0, -tK));
            double arbLiveBoost = turboBoost;
            const TurboData* turbo = config.engine.turbo ? &*config.engine.turbo : nullptr;
            double arbSteadyBoost = turbo != nullptr ? turboSteadyBoost(*turbo, rpmNow) : 0.0;
            if (config.engine.extraTurbos) {
                const std::vector<TurboData>& extra = *config.engine.extraTurbos;
                for (std::size_t i = 0; i < extra.size(); ++i) {
                    arbLiveBoost += extraTurboBoosts[i];
                    arbSteadyBoost += turboSteadyBoost(extra[i], rpmNow);
                }
            }
            const double arbBoostShare = turbo != nullptr && turbocharged
                                             ? js::min(1.0, (1.0 + arbLiveBoost) / (1.0 + arbSteadyBoost))
                                             : 1.0;
            const double tIceCapNm = tCombustionMax * sparkShare * arbBoostShare * powerMult();
            const double iceHeadroomNm = js::max(0.0, tIceCapNm - tIce);
            const double tArb = js::min(js::min(mgukHeadroomNm, roomHeadroomNm), iceHeadroomNm) * arbWeight;
            if (tArb > 0.0) {
                tIce += tArb;
                tIceUncut += tArb;
                tK -= tArb;
                if (tCombustionMax > 1.0) {
                    iceArbPlate = clampTs(plate + tArb / tCombustionMax, icePlate, 1.0);
                }
            }
        }
    }
    if (deployAllowed && turboDeficit > 0.0) {
        const ErsData& ers = config.ers;
        const double deployCapW =
            motorDeployKw ? js::min(ers.ersMaxDeploy, *motorDeployKw * 1000.0) : ers.ersMaxDeploy;
        const double fillW = ers2026 ? ers2026->fillCeilingW * ers.deployEfficiency
                                     : deployCapW * luts.deployVsGear.evaluate(gearF);
        const double fillCap = js::min(luts.mgukDeploy.evaluate(rpmNow), fillW / kOmega);
        tK = js::max(tK, js::min(fillCap * motorShare, tK + turboDeficit));
    }
    if (tK > 0.0) {
        tK *= limiterShare * powerMult();
    }
    double tKUncut = motorShare > 0.05 ? js::max(0.0, tK) / motorShare : lastMotorDriveNm;
    if (luts.powerCap) {
        const Lut& powerCap = *luts.powerCap;
        const double speedShare = luts.powerCapVsSpeed ? luts.powerCapVsSpeed->evaluate(speedKmh) : 1.0;
        const double dOmegaPos = js::max(0.0, powerCapOmegaStep);
        const double rpmAhead = (omegaE + dOmegaPos * static_cast<double>(kSubsteps)) * kRads2Rpm;
        const double capW =
            js::min(powerCap.evaluate(rpmNow), powerCap.evaluate(rpmAhead)) * speedShare * 1000.0;
        const double capNm = capW / ((omegaE + dOmegaPos) * gbEfficiency);
        const double socTarget =
            config.hybridDials && config.hybridDials->socTarget ? *config.hybridDials->socTarget : 0.5;
        const bool motorGivesWay = motorDeployKw.has_value() && soc < socTarget;
        std::tie(tIce, tK) = underShaftLimit(tIce, tK, capNm, motorGivesWay);
        std::tie(tIceUncut, tKUncut) = underShaftLimit(tIceUncut, tKUncut, capNm, false);
    }
    mgukTorque = tK;
    lastIceDriveNm = tIceUncut;
    lastMotorDriveNm = tKUncut;
    stepIcePowerSumW += js::max(0.0, tIce * omegaE);
    stepShaftPowerSumW += js::max(0.0, (tIce + tK) * omegaE * gbEfficiency * engage);
    stepPowerSamples += 1;
    const double crankBrake = js::max(0.0, -(tIce + tK));
    const ElectricDriveAccounting* acctAll = config.electricDrive && config.electricDrive->accounting
                                                 ? &*config.electricDrive->accounting
                                                 : nullptr;
    const std::optional<double> rearCorrection =
        acctAll != nullptr ? acctAll->brakeRearCorrectionNm : std::nullopt;
    const bool correctionSet = rearCorrection && *rearCorrection != 0.0 && !std::isnan(*rearCorrection);
    const double brakeEff = 1.0;
    const double driveBrake = (inp.brake > 0.05 || liftW > 0.0) && byWire && !correctionSet
                                  ? (crankBrake * engage * std::abs(ratio) * brakeEff) / 2.0
                                  : 0.0;
    double engineSpinNm = 0.0;
    if (byWire && !correctionSet) {
        const bool shifting = shiftTimer > 0.0 || shiftCut || downshifting;
        SpinInput si;
        si.decelMs2 = -telemetry.lonG * kG;
        si.forwardMs = velocity.dot(ez);
        si.clutch = gear > 0 && !shifting && !stalled ? engage : 0.0;
        si.ratio = ratio;
        si.engineInertia = config.engine.inertia;
        si.radiusM = 0.5 * (wheels[dl].rollingRadius + wheels[dr].rollingRadius);
        const double spin = v4Drive.engineSpin.step(h, si);
        if (inp.brake > 0.05) {
            engineSpinNm = 0.5 * spin;
        }
    }
    double brakingW = 0.0;
    double brakesNm = 0.0;
    const double rearGiveNm =
        acctAll != nullptr && gear > 0 ? rearCorrection.value_or(0.0) * acRecovery * std::abs(ratio) : 0.0;
    const double handbrakeTorqueNm = config.brakes.handbrakeTorqueNm.value_or(0.0);
    const std::array<TyreRuntime, 2>& tyres = tyreByCompound[tyreIndex].second;
    for (std::size_t i = 0; i < 4; ++i) {
        WheelState& w = wheels[i];
        const double wheelScale = inp.brakeWheelScale ? (*inp.brakeWheelScale)[i] : 1.0;
        const bool absModulating = wheelScale < 0.999 && inp.brake > 0.01;
        w.brakePressure = stepWheelHydraulicPressure(w.brakePressure, inp.brake * wheelScale, absModulating,
                                                     brakeHydraulics, h);
        double demand = w.brakePressure * brMaxTorqueNm * (w.isFront ? bias : 1.0 - bias);
        if (rearGiveNm > 0.0 && !w.isFront) {
            demand = js::max(0.0, demand - rearGiveNm);
        }
        double friction = demand;
        if (i == dl || i == dr) {
            friction =
                engineSpinNm > 0.0
                    ? rearDiscNm(demand, driveBrake, engineSpinNm * js::min(1.0, w.brakePressure / inp.brake))
                    : js::max(0.0, demand - driveBrake);
        }
        friction *= w.brakeDisc.muFactor;
        w.brakeFrictionTorqueNm = friction;
        brakingW += friction * std::abs(w.omega);
        brakesNm += friction;
        const TyresCompoundData& compoundData = tyres[w.isFront ? 0 : 1].data;
        const TyresModelData& tm = compoundData.modelData;
        const double rollV = w.vx;
        const TyresPressureData& pd = compoundData.pressureData;
        const double softDrag =
            1.0 + pd.pressureRollingGain.value_or(0.0) * (pd.optimalPsi / js::max(1.0, w.pressurePsi) - 1.0);
        const double scrub = tm.rollingResistanceSlipGain.value_or(0.0) *
                             js::min(w.combinedSlip, tm.rollingResistanceSlipMax.value_or(kScrubMaxSlip)) *
                             js::min(1.0, std::abs(w.omega) / kScrubFullSpinRads);
        const double rollingResistance =
            (tm.rollingResistance + tm.rollingResistanceSpeedSq.value_or(0.0) * rollV * rollV) * softDrag *
            (1.0 + scrub * softDrag);
        double handbrake = 0.0;
        if (inp.handbrake && !w.isFront && *inp.handbrake != 0.0 && !std::isnan(*inp.handbrake)) {
            handbrake = *inp.handbrake * handbrakeTorqueNm;
        }
        w.brakeTorqueNm = friction + handbrake + w.fz * rollingResistance * w.rollingRadius;
    }
    if (config.differential.brakeLock) {
        const BrakeLock& brakeLock = *config.differential.brakeLock;
        const BrakeLockStage& map = tIce + tK > 0.0 ? brakeLock.power : brakeLock.coast;
        for (const std::array<std::size_t, 2>& pair : drivenPairs) {
            const std::size_t pl = pair[0];
            const std::size_t pr = pair[1];
            const double l = std::abs(wheels[pl].omega);
            const double r = std::abs(wheels[pr].omega);
            const double spin = js::max(l, r) / js::max(1.0, js::min(l, r)) - 1.0;
            const double share =
                clampTs((spin - map.deadZone) / js::max(1e-6, map.fullSpin - map.deadZone), 0.0, 1.0);
            wheels[l > r ? pl : pr].brakeTorqueNm += share * map.torqueNm;
        }
    }
    const double ie = config.engine.inertia;
    std::array<double, 4> iw{};
    std::array<double, 4> wW{};
    for (std::size_t i = 0; i < 4; ++i) {
        iw[i] = axles[wheels[i].isFront ? 0 : 1].wheelInertia - v4.beltSpinInertia[i] + h * rimDamping[i];
        wW[i] = wheels[i].omega + (tyreTorque[i] / iw[i]) * h;
    }
    double eAxleNm = 0.0;
    if (luts.eAxle) {
        const Lut& eAxleLut = *luts.eAxle;
        const std::size_t el = eAxleWheels[0];
        const std::size_t er = eAxleWheels[1];
        double left = 0.5;
        const double loadL = wheels[el].fz;
        const double loadR = wheels[er].fz;
        const bool vectoring = eAxleVectoring > 0.0;
        const bool grounded = !vectoring || loadL + loadR > 0.0;
        if (vectoring && grounded) {
            left = clampTs(0.5 + eAxleVectoring * (loadL / (loadL + loadR) - 0.5), 0.0, 1.0);
        }
        eAxleLeftShare = left;
        const double omega = std::abs(0.5 * (wheels[el].omega + wheels[er].omega));
        const double table = js::max(0.0, eAxleLut.evaluate((omega * 30.0) / kPi));
        const EAxleBattery* bat = config.eAxle && config.eAxle->battery ? &*config.eAxle->battery : nullptr;
        const double spin = js::max(wheels[el].slipRatio, wheels[er].slipRatio);
        const double spinEase = clampTs((0.25 - spin) / 0.13, 0.0, 1.0);
        if (hasAcct) {
            if (acAxleShare > 0.0 && grounded) {
                eAxleNm = table * acAxleShare * spinEase * powerMult();
                wW[el] += (left * eAxleNm * h) / iw[el];
                wW[er] += ((1.0 - left) * eAxleNm * h) / iw[er];
            }
        } else if (hasEd) {
            if (hasEdAxle && gear > 0 && inp.throttle > 0.0 && edHeld > 0.0 && grounded) {
                const ElectricDriveData& ed = *config.electricDrive;
                const ElectricDriveMode& edMode =
                    electricDriveMode < ed.modes.size() ? ed.modes[electricDriveMode] : ed.modes.front();
                const DeliveryLuts& dLuts = electricDriveMode < deliveryLuts.size()
                                                ? deliveryLuts[electricDriveMode]
                                                : deliveryLuts.front();
                std::array<double, 16> axleF = axleDeliveryFilter;
                const std::span<const DeliveryStage> stages =
                    edMode.axle ? std::span<const DeliveryStage>(*edMode.axle)
                                : std::span<const DeliveryStage>();
                const double share = deliveryShare(stages, dLuts.axle, axleF, inp, speedKmh, rpmNow, h);
                axleDeliveryFilter = axleF;
                eAxleNm = table * share * spinEase * edHeld * powerMult();
                wW[el] += (left * eAxleNm * h) / iw[el];
                wW[er] += ((1.0 - left) * eAxleNm * h) / iw[er];
            }
        } else if (gear > 0 && inp.throttle > 0.0 && grounded) {
            const double held = bat != nullptr ? clampTs(eAxleCharge / kEAxleFadeCharge, 0.0, 1.0) : 1.0;
            eAxleNm = table * clampTs(inp.throttle, 0.0, 1.0) * spinEase * held * powerMult();
            wW[el] += (left * eAxleNm * h) / iw[el];
            wW[er] += ((1.0 - left) * eAxleNm * h) / iw[er];
        }
        if (bat != nullptr && eAxleBatteryJ > 0.0 && !hasEd) {
            const double engineW = bat->engineChargeW.value_or(0.0);
            const double regenW = js::min(js::min(brakingW, kEAxleRegenMaxG * kG * totalMassKg * speedMs()),
                                          table * omega + engineW);
            const double fromEngineW = inp.brake > kEAxleEngineChargeBrake || stalled
                                           ? 0.0
                                           : engineW * (1.0 - clampTs(inp.throttle, 0.0, 1.0));
            const double netW = kEAxleChargeEfficiency * (regenW + fromEngineW) - eAxleNm * omega;
            eAxleCharge = clampTs(eAxleCharge + (netW * h) / eAxleBatteryJ, 0.0, 1.0);
        }
    }
    eAxleTorqueNm = eAxleNm;
    const double tCrank = tIce + tK;
    const double tDriveline = tCrank > 0.0 ? tCrank * (1.0 - (1.0 - gbEfficiency) * engage) : tCrank;
    double wE = engineOmega + (tDriveline / ie) * h;
    std::array<double, 4> accB{};
    double accC = 0.0;
    double accD = 0.0;
    const double half = 0.5 * ratio;
    double mC = ratio != 0.0 ? 1.0 / (1.0 / ie + (half * half) / iw[dl] + (half * half) / iw[dr]) : 0.0;
    double mD = 1.0 / (1.0 / iw[dl] + 1.0 / iw[dr]);
    const std::optional<Halfshaft> shaft = config.differential.halfshaft;
    double gammaC = 0.0;
    double biasC = 0.0;
    double gammaD = 0.0;
    double biasD = 0.0;
    if (shaft) {
        const double k = shaft->stiffnessNmPerRad;
        const double cS = shaft->dampingNmsPerRad;
        if (ratio != 0.0) {
            const double kC = (2.0 * k) / (ratio * ratio);
            const double denC = (2.0 * cS) / (ratio * ratio) + h * kC;
            gammaC = 1.0 / (h * denC);
            biasC = (kC * ratio * shaftTwistMeanRad) / denC;
            mC = 1.0 / (1.0 / mC + gammaC);
        }
        const double denD = 0.5 * cS + h * 0.5 * k;
        gammaD = 1.0 / (h * denD);
        biasD = (0.5 * k * -2.0 * shaftTwistHalfDiffRad) / denD;
        mD = 1.0 / (1.0 / mD + gammaD);
    }
    const DifferentialData& diffCfg = config.differential;
    const DifferentialSettingsUnits& diff = diffCfg.settings;
    const double hiSpdKmh = diffCfg.hiSpdSwitchKmh.value_or(250.0);
    const double turnedIn =
        smoothstepAt(std::abs(inp.steer) * maxSteerRad * kRad2Deg, kDiffTurnedInDeg[0], kDiffTurnedInDeg[1]);
    const double brakeW = smoothstepAt(inp.brake, kDiffBrakePhase[0], kDiffBrakePhase[1]);
    const double powerW = smoothstepAt(inp.throttle, kDiffPowerPhase[0], kDiffPowerPhase[1]);
    double entryW = brakeW * (1.0 - turnedIn * (1.0 - brakeW));
    double exitW = powerW * (1.0 - turnedIn * (1.0 - powerW)) * (1.0 - brakeW);
    double powerCoeff = 0.0;
    double coastCoeff = lerp(diff.coast, diffCfg.coastBraking.value_or(diff.coast), entryW);
    if (diffCfg.threePhase == std::optional<bool>(true)) {
        const double hiSpdW = speedKmh < 1.0 ? 1.0
                                             : smoothstepAt(speedKmh, hiSpdKmh - kDiffHispdBlendKmh,
                                                            hiSpdKmh + kDiffHispdBlendKmh);
        entryW *= 1.0 - hiSpdW;
        exitW = js::max(exitW, hiSpdW);
        const double mid = diffDialLevel(diffMidLevel);
        powerCoeff = lerp(mid, diffDialLevel(diffExitLevel), exitW);
        coastCoeff = lerp(mid, diffDialLevel(diffEntryLevel), entryW);
    } else {
        powerCoeff =
            clampTs((diff.power * rampDiffDial(diffExitLevel)) / rampDiffDial(diffExitDefault), 0.0, 1.0);
        coastCoeff =
            clampTs((coastCoeff * rampDiffDial(diffEntryLevel)) / rampDiffDial(diffEntryDefault), 0.0, 1.0);
    }
    const double rampShare = v4DiffShare[0];
    const double preloadShare = v4DiffShare[1];
    powerCoeff *= rampShare;
    coastCoeff *= rampShare;
    diffActivePhase = entryW > 0.5 ? DiffPhase::Entry : exitW > 0.5 ? DiffPhase::Exit : DiffPhase::Mid;
    const double lockPower = powerCoeff * diff.frictionFaces * cot(diff.powerRampDeg);
    const double lockCoast = coastCoeff * diff.frictionFaces * cot(diff.coastRampDeg);
    const bool v4Line = !config.awd && !luts.eAxle && dl != dr;
    if (v4Line) {
        solveDrivelineV4(h, ratio, clutchCap, tDriveline, tyreTorque, wW, iw, {powerCoeff, coastCoeff});
    } else {
        const double diffPreload = diff.preload * preloadShare;
        double lockTorque = diffPreload;
        const AwdData* awd = config.awd ? &*config.awd : nullptr;
        const bool awdCoupled = awd != nullptr && coupledWheels.has_value();
        double accX = 0.0;
        double accS = 0.0;
        double mX = 0.0;
        double gammaX = 0.0;
        double xLo = 0.0;
        double xHi = 0.0;
        double mS = 0.0;
        double lockPowerS = 0.0;
        double lockCoastS = 0.0;
        double lockS = 0.0;
        std::size_t sl = 0;
        std::size_t sr = 0;
        if (awdCoupled) {
            sl = (*coupledWheels)[0];
            sr = (*coupledWheels)[1];
            const double ramp = js::max(1e-6, awd->centre.rampNmPerRadS);
            gammaX = 1.0 / (h * ramp);
            mX = 1.0 / (0.25 * (1.0 / iw[sl] + 1.0 / iw[sr] + 1.0 / iw[dl] + 1.0 / iw[dr]) + gammaX);
            const double gate = clampTs(inp.throttle / kAwdThrottleEngage, 0.0, 1.0) *
                                clampTs(1.0 - inp.brake / kAwdBrakeRelease, 0.0, 1.0);
            const Lut* byGear = awd->centre.maxTorqueByGear && gear > 0 && luts.awdCentreByGear
                                    ? &*luts.awdCentreByGear
                                    : nullptr;
            const double cap =
                (byGear != nullptr ? byGear->evaluate(gearF) : awd->centre.maxTorqueNm) * gate * h;
            const double capOverrun = awd->centre.overrunTorqueNm.value_or(0.0) *
                                      (1.0 - clampTs(inp.throttle / kAwdThrottleEngage, 0.0, 1.0)) * h;
            if (ratio < 0.0) {
                xLo = -cap;
                xHi = capOverrun;
            } else {
                xHi = cap;
                xLo = -capOverrun;
            }
            mS = 1.0 / (1.0 / iw[sl] + 1.0 / iw[sr]);
            const DifferentialSettingsUnits& sd = awd->secondaryDiff;
            lockPowerS = sd.power * sd.frictionFaces * cot(sd.powerRampDeg);
            lockCoastS = sd.coast * sd.frictionFaces * cot(sd.coastRampDeg);
            lockS = sd.preload;
        }
        const double secondaryPreload = awd != nullptr ? awd->secondaryDiff.preload : 0.0;
        for (std::size_t it = 0; it < kSolverIterations; ++it) {
            for (std::size_t i = 0; i < 4; ++i) {
                const double max = wheels[i].brakeTorqueNm * h;
                const double prev = accB[i];
                accB[i] = clampTs(prev - wW[i] * iw[i], -max, max);
                wW[i] += (accB[i] - prev) / iw[i];
            }
            if (clutchCap > 0.0 && ratio != 0.0) {
                const double c = wE - half * (wW[dl] + wW[dr]);
                const double max = clutchCap * h;
                const double prev = accC;
                accC = clampTs(prev - (c + biasC + gammaC * prev) * mC, -max, max);
                const double d = accC - prev;
                wE += d / ie;
                wW[dl] -= (half * d) / iw[dl];
                wW[dr] -= (half * d) / iw[dr];
            }
            if (awdCoupled) {
                const double c = 0.5 * (wW[sl] + wW[sr]) - 0.5 * (wW[dl] + wW[dr]);
                const double prev = accX;
                accX = clampTs(prev - (c + gammaX * prev) * mX, xLo, xHi);
                const double d = 0.5 * (accX - prev);
                wW[sl] += d / iw[sl];
                wW[sr] += d / iw[sr];
                wW[dl] -= d / iw[dl];
                wW[dr] -= d / iw[dr];
            }
            double tIn = (-accC / h) * ratio;
            if (awd != nullptr) {
                tIn -= accX / h;
            }
            lockTorque = diffPreload + std::abs(tIn) * (tIn >= 0.0 ? lockPower : lockCoast);
            {
                const double c = wW[dl] - wW[dr];
                const double max = lockTorque * h;
                const double prev = accD;
                accD = clampTs(prev - (c + biasD + gammaD * prev) * mD, -max, max);
                const double d = accD - prev;
                wW[dl] += d / iw[dl];
                wW[dr] -= d / iw[dr];
            }
            if (awdCoupled) {
                const double tInS = (ratio < 0.0 ? -accX : accX) / h;
                lockS = secondaryPreload + std::abs(tInS) * (tInS >= 0.0 ? lockPowerS : lockCoastS);
                const double c = wW[sl] - wW[sr];
                const double max = lockS * h;
                const double prev = accS;
                accS = clampTs(prev - c * mS, -max, max);
                const double d = accS - prev;
                wW[sl] += d / iw[sl];
                wW[sr] -= d / iw[sr];
            }
        }
        lsdLockTorque = lockTorque;
        if (awd != nullptr) {
            centreCouplingTorqueNm = accX / h;
            coupledLockTorqueNm = lockS;
        }
        if (shaft) {
            const double k = shaft->stiffnessNmPerRad;
            const double den = shaft->dampingNmsPerRad + h * k;
            const double tMean = clutchCap > 0.0 && ratio != 0.0 ? -(accC / h) * half : 0.0;
            shaftTwistMeanRad += (h * (tMean - k * shaftTwistMeanRad)) / den;
            shaftTwistHalfDiffRad += (h * (accD / h - k * shaftTwistHalfDiffRad)) / den;
        }
        engineOmega = js::max(0.0, wE);
        for (std::size_t i = 0; i < 4; ++i) {
            wheels[i].driveTorqueNm = i == dl || i == dr ? -(accC / h) * half : 0.0;
            wheels[i].omega = wW[i];
        }
        if (awdCoupled) {
            const double tX = (0.5 * accX) / h;
            wheels[dl].driveTorqueNm -= tX;
            wheels[dr].driveTorqueNm -= tX;
            wheels[sl].driveTorqueNm = tX;
            wheels[sr].driveTorqueNm = tX;
        }
        if (eAxleNm > 0.0) {
            wheels[eAxleWheels[0]].driveTorqueNm += eAxleLeftShare * eAxleNm;
            wheels[eAxleWheels[1]].driveTorqueNm += (1.0 - eAxleLeftShare) * eAxleNm;
        }
    }
    const ErsData& ers = config.ers;
    double pMech = tK * engineOmega;
    if (acctAll != nullptr) {
        const ElectricDriveAccounting& acct = *acctAll;
        const std::size_t el = eAxleWheels[0];
        const std::size_t er = eAxleWheels[1];
        const double axleOmegaEa = std::abs(0.5 * (wheels[el].omega + wheels[er].omega));
        const double full = ers.ersMaxCharge;
        double charge = ersEnergyJ / full;
        double gainPerS = 0.0;
        const double drivenOmegaNow = std::abs(0.5 * (wheels[dl].omega + wheels[dr].omega));
        if (acct.brakeChargeOnly == std::optional<bool>(true)) {
            if (charge < 1.0 && drivenOmegaNow >= 3.0) {
                gainPerS += 0.5 * brakesNm * drivenOmegaNow * acct.chargePerJ * acRecovery;
            }
        } else if (charge < 1.0 && gear != 0 && ratio != 0.0) {
            const double overrunNm = js::max(0.0, -(tIce + edDeployNm));
            gainPerS += (0.5 * brakesNm * drivenOmegaNow + overrunNm * std::abs(ratio) * drivenOmegaNow) *
                        acct.chargePerJ * acRecovery;
        }
        if (acct.heatChargePerS && config.engine.turbo && charge < 1.0 && *acct.heatChargePerS != 0.0 &&
            !std::isnan(*acct.heatChargePerS) && config.engine.turbo->maxBoost > 0.0 &&
            !(acct.buttonOverride == std::optional<bool>(true) && electricDriveButton)) {
            double liveB = turboBoost;
            double maxB = config.engine.turbo->maxBoost;
            if (config.engine.extraTurbos) {
                const std::vector<TurboData>& extra = *config.engine.extraTurbos;
                for (std::size_t i = 0; i < extra.size(); ++i) {
                    liveB += extraTurboBoosts[i];
                    maxB += extra[i].maxBoost;
                }
            }
            gainPerS += *acct.heatChargePerS * clampTs(liveB / maxB, 0.0, 1.0);
        }
        const double engineInW = kEAxleChargeEfficiency * edGenNm * std::abs(engineOmega);
        const double before = charge;
        charge = clampTs(charge + js::max(0.0, gainPerS) * h + (engineInW * h) / full, 0.0, 1.0);
        charge = js::max(0.0, charge - acDrain);
        ersEnergyJ = charge * full;
        lapDeployJ +=
            (js::max(0.0, edDeployNm) * std::abs(engineOmega) + js::max(0.0, eAxleNm) * axleOmegaEa) * h;
        lapHarvestJ += js::max(0.0, charge - before + acDrain) * full;
    } else if (config.electricDrive) {
        const ElectricDriveData& ed = *config.electricDrive;
        const std::size_t el = eAxleWheels[0];
        const std::size_t er = eAxleWheels[1];
        const double axleOmegaEa = std::abs(0.5 * (wheels[el].omega + wheels[er].omega));
        const double axleCapW =
            luts.eAxle ? js::max(0.0, luts.eAxle->evaluate((axleOmegaEa * 30.0) / kPi)) * axleOmegaEa : 0.0;
        const double crankOmega = std::abs(engineOmega);
        const double crankCapW =
            gear != 0 ? js::max(0.0, luts.mgukDeploy.evaluate((crankOmega * 30.0) / kPi)) * crankOmega : 0.0;
        const double regenW =
            js::min(js::min(brakingW, ed.regenMaxG.value_or(kEAxleRegenMaxG) * kG * totalMassKg * speedMs()),
                    axleCapW + crankCapW);
        const double crankW = mgukTorque * engineOmega;
        const double outW = js::max(0.0, crankW) + js::max(0.0, eAxleNm) * axleOmegaEa;
        const double inW = kEAxleChargeEfficiency * (regenW + js::max(0.0, -crankW));
        ersEnergyJ = clampTs(ersEnergyJ + (inW - outW) * h, 0.0, ers.ersMaxCharge);
        lapDeployJ += outW * h;
        lapHarvestJ += inW * h;
    } else if (pMech > 0.0) {
        if (f12025 && pMguH > 0.0) {
            const double pDirectMech = js::min(pMech, pMguH * ers.deployEfficiency);
            double pEsMech = js::max(0.0, pMech - pDirectMech);
            const double room = js::max(0.0, js::min(ers.deployPerLapJ - lapDeployJ, ersEnergyJ));
            const double wantEs = (pEsMech / ers.deployEfficiency) * h;
            if (wantEs > room) {
                pEsMech = (room * ers.deployEfficiency) / h;
                const double totalMech = pDirectMech + pEsMech;
                const double scale = pMech > 0.0 ? totalMech / pMech : 0.0;
                pMech = totalMech;
                mgukTorque *= scale;
                lastMotorDriveNm *= scale;
            }
            const double eDirect = (pDirectMech / ers.deployEfficiency) * h;
            const double eEs = (pEsMech / ers.deployEfficiency) * h;
            ersEnergyJ = js::max(0.0, ersEnergyJ - eEs);
            lapDeployJ += eEs;
            lapDirectDeployJ += eDirect;
            lapMguHHarvestJ += eDirect;
            const double pSurplus = js::max(0.0, pMguH - pDirectMech / ers.deployEfficiency);
            if (pSurplus > 0.0) {
                const double eSurplus = pSurplus * h;
                ersEnergyJ = js::min(ers.ersMaxCharge, ersEnergyJ + eSurplus);
                lapMguHHarvestJ += eSurplus;
            }
        } else {
            const double room = ers2026 ? ersEnergyJ : js::min(ers.deployPerLapJ - lapDeployJ, ersEnergyJ);
            const double want = (pMech / ers.deployEfficiency) * h;
            if (want > room) {
                const double scale = js::max(0.0, room) / want;
                pMech *= scale;
                mgukTorque *= scale;
                lastMotorDriveNm *= scale;
            }
            const double e = (pMech / ers.deployEfficiency) * h;
            ersEnergyJ = js::max(0.0, ersEnergyJ - e);
            lapDeployJ += e;
        }
    } else if (pMech < 0.0) {
        double e = -pMech * ers.harvestEfficiency * h;
        if (ers2026 || f12025) {
            const double room = js::max(0.0, ersRechargeLimitJ() - lapHarvestJ);
            if (e > room) {
                const double scale = room / e;
                pMech *= scale;
                mgukTorque *= scale;
                e = room;
            }
        }
        ersEnergyJ = js::min(ers.ersMaxCharge, ersEnergyJ + e);
        lapHarvestJ += e;
        if (f12025 && pMguH > 0.0) {
            const double eH = pMguH * h;
            ersEnergyJ = js::min(ers.ersMaxCharge, ersEnergyJ + eH);
            lapMguHHarvestJ += eH;
        }
    } else if (f12025 && pMguH > 0.0) {
        const double eH = pMguH * h;
        ersEnergyJ = js::min(ers.ersMaxCharge, ersEnergyJ + eH);
        lapMguHHarvestJ += eH;
    }
    if (luts.powerCap) {
        powerCapOmegaStep = engineOmega - omegaAtStart;
    }
    if (ers2026) {
        const double deployEff = config.ers.deployEfficiency;
        const double harvestEff = config.ers.harvestEfficiency;
        if (!shiftCut) {
            ers2026->lastDcW = pMech > 0.0 ? pMech / deployEff : 0.0;
        }
        ersOmegaStep = engineOmega - omegaAtStart;
        if (brakeWantW > 0.0 && std::isfinite(trackProgress)) {
            const double w =
                js::min(brakeWantW, luts.mgukHarvest.evaluate(rpm()) * js::max(0.0, engineOmega));
            const double bins = static_cast<double>(kErsLapBins);
            const double bin = js::min(bins - 1.0, js::max(0.0, std::floor(trackProgress * bins)));
            lapBrakeHarvestJ[static_cast<std::size_t>(bin)] += w * harvestEff * h;
        }
    }
}

double VehiclePhysics::autoClutchRpm(double rpmNow) const {
    const DrivelineV4State& st = v4Drive.state;
    if (v4Drive.params && st.valid) {
        const DrivelineV4Params& p = *v4Drive.params;
        const double omegaGb = st.omegaGb + (engineOmega - st.omegaEngEnd);
        const double ie = p.torsion.iEng;
        const double ig = p.torsion.iGb;
        return ((ie * engineOmega + ig * omegaGb) / (ie + ig)) * kRads2Rpm;
    }
    return rpmNow;
}

void VehiclePhysics::solveDrivelineV4(double h, double ratio, double clutchCap, double tEng,
                                      const std::array<double, 4>& tyreTorque,
                                      const std::array<double, 4>& wW, const std::array<double, 4>& iw,
                                      std::array<double, 2> coeff) {
    const std::size_t dl = drivenWheels[0];
    const std::size_t dr = drivenWheels[1];
    const auto whole = [this](std::size_t i) { return axles[wheels[i].isFront ? 0 : 1].wheelInertia; };
    const double maxFlange =
        0.5 * js::min(whole(dl) - v4.beltSpinInertia[dl], whole(dr) - v4.beltSpinInertia[dr]);
    DrivelineV4Params params;
    if (v4Drive.params) {
        params = *v4Drive.params;
    } else {
        std::optional<std::array<double, 2>> halfshaft;
        if (config.differential.halfshaft) {
            halfshaft = std::array<double, 2>{config.differential.halfshaft->stiffnessNmPerRad,
                                              config.differential.halfshaft->dampingNmsPerRad};
        }
        DrivelineV4Params p = DrivelineV4Params::forCar(config.engine.inertia, totalMassKg,
                                                        0.5 * (whole(dl) + whole(dr)), halfshaft);
        if (maxFlange > 0.0) {
            p.iFlange = js::min(p.iFlange, maxFlange);
        }
        v4Drive.params = p;
        params = p;
    }
    if (maxFlange > 0.0) {
        params.iFlange = js::min(params.iFlange, maxFlange);
    }
    const DifferentialSettingsUnits& ds = config.differential.settings;
    const std::array<double, 2> delta = v4Drive.rampDeltaDeg;
    const double preload = ds.preload * v4DiffShare[1];
    const SalisburyDiff diff =
        v4Drive.diffCache.get(params, {preload, coeff[0], coeff[1], ds.frictionFaces,
                                       ds.powerRampDeg + delta[0], ds.coastRampDeg + delta[1]});
    std::array<double, 4> wheelInertia = iw;
    std::array<double, 4> wheelFree = wW;
    std::array<double, 4> wheelOmega{};
    std::array<double, 4> brakeNm{};
    for (std::size_t i = 0; i < 4; ++i) {
        wheelOmega[i] = wheels[i].omega;
        brakeNm[i] = wheels[i].brakeTorqueNm;
    }
    for (const std::size_t d : {dl, dr}) {
        wheelInertia[d] = iw[d] - params.iFlange;
        wheelFree[d] = wheelOmega[d] + (tyreTorque[d] / wheelInertia[d]) * h;
    }
    DrivelineV4Input in;
    in.h = h;
    in.omegaEng = engineOmega;
    in.tEng = tEng;
    in.ratio = ratio;
    in.clutchCapNm = clutchCap;
    in.driven = {dl, dr};
    in.wheelOmega = wheelOmega;
    in.wheelFree = wheelFree;
    in.wheelInertia = wheelInertia;
    in.brakeNm = brakeNm;
    in.tActiveClamp = 0.0;
    const DrivelineV4Output out = lcd::v4::solveDrivelineV4(params, v4Drive.state, in, diff);
    engineOmega = out.omegaEng;
    for (std::size_t i = 0; i < 4; ++i) {
        wheels[i].omega = out.wheelOmega[i];
        wheels[i].driveTorqueNm = 0.0;
    }
    wheels[dl].driveTorqueNm = out.driveTorqueNm[0];
    wheels[dr].driveTorqueNm = out.driveTorqueNm[1];
    const DrivelineV4State& st = v4Drive.state;
    lsdLockTorque = st.capacityNm;
    shaftTwistMeanRad = 0.5 * (st.twistHalf[0] + st.twistHalf[1]);
    shaftTwistHalfDiffRad = 0.5 * (st.twistHalf[0] - st.twistHalf[1]);
}

} // namespace lcd::v4
