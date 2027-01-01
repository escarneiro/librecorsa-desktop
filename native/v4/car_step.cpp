#include "v4/car_state.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <algorithm>
#include <cmath>

/// The car's outer step (upstream's `vehicle/step.rs`) and its engine's health (`engine_health.rs`)
namespace lcd::v4 {

namespace {
constexpr double kCoolantBoilC = 129.0;
constexpr double kOverheatFailDoseKs = 600.0;
constexpr double kOverrevBentDose = 0.01;
constexpr double kOverrevFailDose = 0.05;
constexpr double kOverrevPowerLoss = 0.08;
constexpr double kOverrevMinHeadroom = 0.02;
} // namespace

void VehiclePhysics::step(double dtSeconds, const VehicleInputs& inputs, const VehicleEnv& env) {
    const VehicleInputs inp = sanitizeInputs(inputs);
    handleEdges(inp);
    const double safeDt = std::isfinite(dtSeconds) && dtSeconds > 0.0 ? dtSeconds : 0.0;
    timeAccumulator = js::min(timeAccumulator + safeDt, 0.1);
    std::uint32_t fixedSteps = 0;
    double a = timeAccumulator;
    while (a >= kFixedDt) {
        fixedSteps += 1;
        a -= kFixedDt;
    }
    if (fixedSteps > 0) {
        const double cmdSteerRad = -inp.steer * maxSteerRad;
        cmdSteerRateRadS = std::isfinite(lastCmdSteerRad) ? (cmdSteerRad - lastCmdSteerRad) /
                                                                (static_cast<double>(fixedSteps) * kFixedDt)
                                                          : 0.0;
        lastCmdSteerRad = cmdSteerRad;
    }
    std::uint32_t steps = 0;
    while (timeAccumulator >= kFixedDt) {
        timeAccumulator -= kFixedDt;
        outerStep(inp, env);
        steps += 1;
    }
    lastStepTimeS = static_cast<double>(steps) * kFixedDt;
}

void VehiclePhysics::outerStep(const VehicleInputs& inp, const VehicleEnv& env) {
    const double dt = kFixedDt;
    lastInputs = inp;
    wallContactStep = false;
    wallImpactStep = 0.0;
    updateDrs(inp, dt, env);
    if (pendingShift != 0 && shiftTimer <= 0.0 && patternLockS <= 0.0) {
        const std::int8_t dir = pendingShift;
        pendingShift = 0;
        paddleShift(dir, inp);
    }
    autoShiftFor(inp.throttle, inp.brake);
    prevVelocity = velocity;
    const std::size_t substeps = activeSubsteps();
    const double h = dt / static_cast<double>(substeps);
    aiStepTick += 1;
    for (std::size_t k = 0; k < substeps; ++k) {
        // On V4 the ground is probed every substep
        probeElapsedS += h;
        substep(h, inp, true, probeElapsedS, k == 0, *env.ground, env.walls, env.ersBrakeAheadAt);
        probeElapsedS = 0.0;
    }
    if (config.aero.plankOutline && !aiLitePhysics) {
        probePlankOutline(dt, *env.ground);
    }
    const auto samples = static_cast<double>(stepPowerSamples);
    iceMechanicalPowerW = stepPowerSamples > 0 ? stepIcePowerSumW / samples : 0.0;
    driveshaftPowerW = stepPowerSamples > 0 ? stepShaftPowerSumW / samples : 0.0;
    stepIcePowerSumW = 0.0;
    stepShaftPowerSumW = 0.0;
    stepPowerSamples = 0;
    if (coolantModel) {
        stepCoolant(dt);
    }
    stepEngineHealth(dt);
    shiftTimer = js::max(0.0, shiftTimer - dt);
    patternLockS = js::max(0.0, patternLockS - dt);
    manualShift.tick(dt);
    sinceUpshiftS += dt;
    sinceDownshiftS += dt;
    limiterTimer = js::max(0.0, limiterTimer - dt);
    stepTurbo(dt);
    const std::uint32_t tick = aiStepTick - 1;
    if (!aiLitePhysics) {
        updateThermal(dt);
    } else if ((tick & 3U) == 0) {
        updateThermal(dt * 4.0);
    }
    updateOutputs(dt);
    if (!aiLitePhysics) {
        if (ffbSubframeLen >= kFfbSubframeMax) {
            std::copy(ffbSubframeSamples.begin() + 1, ffbSubframeSamples.end(), ffbSubframeSamples.begin());
            ffbSubframeLen -= 1;
        }
        const double v =
            ffbStepSamples > 0 ? ffbStepSum / static_cast<double>(ffbStepSamples) : telemetry.ffbTorqueNorm;
        ffbSubframeSamples[ffbSubframeLen] = -v;
        ffbSubframeLen += 1;
    }
    ffbStepSum = 0.0;
    ffbStepSamples = 0;
}

void VehiclePhysics::stepTurbo(double dt) {
    if (!config.engine.turbo || !turbocharged) {
        turboBoostBar = 1.0;
        return;
    }
    const auto& turbo = *config.engine.turbo;
    const double rpmNow = rpm();
    const double idleRpm = config.engine.idleRpm;
    const auto& mode = config.performanceModes.get(performanceMode);
    const double wgScale = clampTs(turboWastegateScale, 0.4, 1.0);
    const double plate = js::max(icePlate, iceArbPlate);
    const double wgCap = turbo.maxBoost * wgScale;
    const double baseTarget = electricOnly ? 0.0 : js::min(wgCap, turboBoostAsked(turbo, rpmNow, plate));
    const auto antiLagged = [&](const TurboData& t, double base) {
        if (t.antiLag && !electricOnly && gear > 0 && rpmNow > t.antiLag->minRpm &&
            plate < t.antiLag->belowPlate) {
            return js::max(base, t.antiLag->boost);
        }
        return base;
    };
    if (config.ers.mguH && !config.electricDrive && ersEnergyJ > 0.0 && mode.deployFraction > 0.0) {
        const auto& mguH = *config.ers.mguH;
        const double rpmReady = smoothstepAt(rpmNow, idleRpm + 500.0, 7500.0);
        const double liftFloor = turboSteadyBoost(turbo, rpmNow) * mguH.liftFloorBoostFraction * rpmReady;
        const double target = js::max(baseTarget, liftFloor);
        const double tau = target > turboBoost ? mguH.spoolUpS : turbo.spoolDownS;
        const double deficit = js::max(0.0, target - turboBoost);
        turboBoost += (target - turboBoost) * js::min(1.0, dt / js::max(1e-6, tau));
        if (deficit > 1e-4 && turbo.maxBoost > 0.0) {
            const double motorW = clampTs(deficit / turbo.maxBoost, 0.0, 1.0) * mguH.motorMaxW;
            const double eMotor = js::min(ersEnergyJ, motorW * dt);
            ersEnergyJ -= eMotor;
            if (mguHPowerW <= 0.0) {
                mguHPowerW = -motorW;
            }
        }
    } else {
        const double target = antiLagged(turbo, baseTarget);
        const double tau = target > turboBoost
                               ? (turbo.spoolUpS * turbo.spoolRefRpm) / js::max(rpmNow, idleRpm)
                               : turbo.spoolDownS;
        turboBoost += (target - turboBoost) * js::min(1.0, dt / js::max(1e-6, tau));
    }
    if (!std::isfinite(turboBoost)) {
        turboBoost = 0.0;
    }
    double bar =
        1.0 + (turbo.maxBoost > 0.0 ? (turbo.displayMaxBoostBar * turboBoost) / turbo.maxBoost : 0.0);
    if (config.engine.extraTurbos) {
        const auto& extra = *config.engine.extraTurbos;
        for (std::size_t i = 0; i < extra.size(); ++i) {
            const auto& et = extra[i];
            const double etWgCap = et.maxBoost * wgScale;
            const double etBase = electricOnly ? 0.0 : js::min(etWgCap, turboBoostAsked(et, rpmNow, plate));
            const double etTarget = antiLagged(et, etBase);
            const double cur = extraTurboBoosts[i];
            const double etTau =
                etTarget > cur ? (et.spoolUpS * et.spoolRefRpm) / js::max(rpmNow, idleRpm) : et.spoolDownS;
            const double next = cur + (etTarget - cur) * js::min(1.0, dt / js::max(1e-6, etTau));
            extraTurboBoosts[i] = std::isfinite(next) ? next : 0.0;
            if (et.maxBoost > 0.0) {
                bar += (et.displayMaxBoostBar * extraTurboBoosts[i]) / et.maxBoost;
            }
        }
    }
    turboBoostBar = bar;
}

void VehiclePhysics::updateOutputs(double dt) {
    updateBasis();
    Vec3 mp = position;
    mp.addScaledVector(ey, -config.chassis.cgHeight);
    modelPosition = mp;
    const double rpmNow = rpm();
    const double bias = brakeBias();
    const VehicleInputs& inp = lastInputs;
    auto& t = telemetry;
    t.speedKmh = velocity.length() * 3.6;
    t.rpm = rpmNow;
    t.gear = gear;
    t.throttle = inp.throttle;
    t.brake = inp.brake;
    t.steer = inp.steer;
    t.clutchEngagement = clutchEngagement;
    t.clutchSlip = clutchSlipNorm;
    t.engineStalled = stall.stalled();
    t.electricOnly = electricOnly;
    if (dt > 0.0) {
        Vec3 v = velocity;
        v.sub(prevVelocity);
        v.divideScalar(dt);
        t.lonG = v.dot(ez) / kG;
        t.latG = v.dot(ex) / kG;
        t.vertG = v.dot(ey) / kG;
    }
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& w = wheels[i];
        t.wheelSpeed[i] = w.omega;
        t.wheelSr[i] = w.slipRatio;
        t.slipAngle[i] = w.slipAngleRad * kRad2Deg;
        t.bumpstopUpTravel[i] = w.bumpStopTravel;
        t.tyreLoadN[i] = w.fz;
        t.circleFraction[i] = w.circleFraction;
        t.surface[i] = w.ground.surface;
        t.surfaceGrip[i] = w.grounded ? w.ground.grip : 0.0;
        t.camberDeg[i] = w.camberLeftRad * kRad2Deg * (w.isLeft ? 1.0 : -1.0);
        t.tyreSurfaceTempC[i] = w.surfaceTempC;
        t.tyreCoreTempC[i] = w.coreTempC;
        t.tyrePressurePsi[i] = w.pressurePsi;
    }
    t.aeroHeightFront = rideFront;
    t.aeroHeightRear = rideRear;
    t.aeroHeight = 0.5 * (rideFront + rideRear);
    t.aeroBalance = aeroDownN > 1.0 ? (100.0 * aeroFrontN) / aeroDownN : 0.0;
    t.downforceN = aeroDownN;
    t.dragN = aeroDragN;
    const auto& ers = config.ers;
    t.ersCharge = ersEnergyJ / ers.ersMaxCharge;
    t.ersCurrentCharge = ersEnergyJ;
    t.ersMaxCharge = ers.ersMaxCharge;
    t.ersMaxDeploy = ers.ersMaxDeploy;
    t.mgukPower = mgukTorque * engineOmega;
    t.ersCharging = t.mgukPower < 0.0;
    t.lapDeployJ = lapDeployJ;
    t.lapHarvestJ = lapHarvestJ;
    t.performanceMode = performanceMode;
    t.drs = drsBlend;
    t.drsOpen = drsOpen;
    t.wallContact = wallContactStep;
    t.wallImpactMs = wallImpactStep;
    t.lsdLockingTorque = lsdLockTorque;
    t.brakeBias = bias;
    t.compound = compound;
}

void VehiclePhysics::setUniformTyreTemps(double tempC) {
    const auto t32 = static_cast<float>(tempC);
    for (auto& w : wheels) {
        w.surfaceTempC = tempC;
        w.coreTempC = tempC;
        for (std::size_t b = 0; b < 3; ++b) {
            w.bandTempsC[b] = tempC;
            w.bandCoreTempsC[b] = tempC;
            w.bandCarcassTempsC[b] = tempC;
        }
        w.circumferentialTempsC.fill(t32);
    }
}

double EngineHealth::health() const {
    if (failed) {
        return 0.0;
    }
    const double used = js::max(overrevDose / kOverrevFailDose, overheatDoseKs / kOverheatFailDoseKs);
    return js::max(0.0, 1.0 - used);
}

double VehiclePhysics::powerMult() const {
    return damagePowerMult * engineHealth.powerShare();
}

double VehiclePhysics::overrevLimitRpm() const {
    const double redline = config.gearbox.gears.redlineRpm;
    const double allowance = config.gearbox.downshift && config.gearbox.downshift->overRevRpm
                                 ? *config.gearbox.downshift->overRevRpm
                                 : 0.0;
    return redline + js::max(allowance, kOverrevMinHeadroom * redline);
}

void VehiclePhysics::stepEngineHealth(double dt) {
    if (!engineWear || engineHealth.failed) {
        return;
    }
    const double redline = config.gearbox.gears.redlineRpm;
    const double rpmNow = rpm();
    const double limit = overrevLimitRpm();
    const bool placed = engineGraceS > 0.0;
    engineGraceS = js::max(0.0, engineGraceS - dt);
    auto& h = engineHealth;
    if (redline > 0.0 && rpmNow > limit && !placed) {
        h.overrevDose += (rpmNow - limit) / redline * dt;
        if (h.overrevDose >= kOverrevBentDose) {
            h.powerLoss = kOverrevPowerLoss;
        }
        if (h.overrevDose >= kOverrevFailDose) {
            h.failed = EngineFailure::OverRev;
        }
    }
    if (coolantModel && coolantTempC > kCoolantBoilC) {
        h.overheatDoseKs += (coolantTempC - kCoolantBoilC) * dt;
        if (h.overheatDoseKs >= kOverheatFailDoseKs) {
            h.failed = EngineFailure::Overheat;
        }
    }
}

} // namespace lcd::v4
