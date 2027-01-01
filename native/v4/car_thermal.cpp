#include "v4/car_state.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"
#include "v4/tyre_laws.hpp"

#include <cmath>
#include <limits>

/// The tyres', brakes' and coolant's heat over one step (upstream's `vehicle/thermal.rs`, its V4 corner:
/// every tyre V4 runs is a brush tyre, and the car refuses any other)
namespace lcd::v4 {

namespace {

float f32Of(double x) {
    return static_cast<float>(x);
}

DirtSurface dirtSurface(Surface s) {
    switch (s) {
    case Surface::Grass:
        return DirtSurface::Grass;
    case Surface::Gravel:
        return DirtSurface::Gravel;
    case Surface::Runoff:
        return DirtSurface::Runoff;
    default:
        return DirtSurface::Clean;
    }
}

double advanceWear(WheelState& w, const TyreRuntime& rt, double slipPower, double wearScale, double wetScale,
                   bool inRace, double dt) {
    const auto& td = rt.data;
    const double v = std::abs(w.vx);
    const auto shares = w.bandLoadShares;
    double wearRate = 0.0;
    if (rt.wearCurve) {
        double load = 1.0;
        if (td.wear && td.wear->loadScaled == true) {
            load = w.fz / td.wear->loadRefN.value_or(rt.fz0);
        }
        wearRate = ((jsHypot(w.slipVelX, w.vy) * load) / (1000.0 * rt.wearOutKm)) * (w.fz > 0.0 ? 1.0 : 0.0);
    } else {
        wearRate = slipPower * 1.4e-8 + w.fz * v * 2.5e-10;
    }
    const double wearScaled = wearRate * dt * wearScale * wetScale;
    const double wearRefC = 0.5 * (rt.peakWindowC[0] + rt.peakWindowC[1]);
    const double gripSurfShare = rt.brush ? kGripTempSurfaceShare : 1.0;
    double wearDelta = 0.0;
    for (std::size_t b = 0; b < 3; ++b) {
        const double tStarC = w.bandCarcassTempsC[b] +
                              gripSurfShare * (w.bandTempsC[b] + w.bandFlashC[b] - w.bandCarcassTempsC[b]);
        const double d = wearScaled * 3.0 * shares[b] * wearTemperatureFactor(tStarC, wearRefC);
        const double bw = js::min(1.0, w.bandWear[b] + d);
        w.bandWear[b] = bw;
        w.bandWearGrip[b] = rt.wearCurve ? rt.wearCurve->evaluate(bw * rt.wearOutKm) : wearGripMultiplier(bw);
        wearDelta += d / 3.0;
    }
    w.wear = (w.bandWear[0] + w.bandWear[1] + w.bandWear[2]) / 3.0;
    if (inRace && wearScale > 0.0) {
        const double topC = rt.peakWindowC[1];
        for (std::size_t b = 0; b < 3; ++b) {
            const double gripTempC =
                w.bandCarcassTempsC[b] + gripSurfShare * (w.bandTempsC[b] - w.bandCarcassTempsC[b]);
            if (gripTempC > topC) {
                const double hKs = w.bandHeatHistoryKs[b] + (gripTempC - topC) * dt;
                w.bandHeatHistoryKs[b] = hKs;
                w.bandHeatGrip[b] = heatHistoryGrip(hKs, rt.heatHistoryLoss);
            }
        }
    }
    return wearDelta;
}

void advanceBrushGrain(WheelState& w, const std::array<double, 2>& peakWindowC, const TreadData& tread,
                       double v, double core, double wearScale, double dt) {
    const double work = w.ground.grip * v * wearScale * dt;
    const double slip = js::min(2.0, w.combinedSlip);
    const double peakFrom = peakWindowC[0];
    if (core < peakFrom) {
        w.grainLevel +=
            jsPow(slip, tread.grainGamma) * work * tread.grainGain * (peakFrom - core) * kTreadConditionRate;
    }
    const double wearOff = tread.wearOffWithSlip == true ? jsPow(slip, tread.grainGamma) * work : work;
    w.grainLevel = clampTs(w.grainLevel - wearOff * tread.grainGain * kGrainWearOffRate, 0.0, 1.0);
}

} // namespace

TyreHeatParams tyreHeatParamsOf(const TyreRuntime& rt, double coldPsi, BrakeCompoundKind compound) {
    const auto& th = rt.data.thermalData;
    const double size = rt.thermalSize;
    const TyreLayers l = rt.layers;
    const RimGas rg = rt.rimGas;
    const auto& sc = th.surfaceCooling;
    const double quad = sc.size() > 2 ? sc[2] : 0.0;
    const auto [peakLo, peakHi] = rt.peakWindowC;
    TyreHeatParams p;
    p.cSurf = l.cSurf * size / 3.0;
    p.cBulk = l.cSub * size / 3.0;
    p.cCarcass = l.cCore * size;
    p.gSurfBulk = l.g12 * size / 3.0;
    p.gBulkCarcass = l.g23 * size / 3.0;
    p.gBandSurf = kBandTreadConductance;
    p.gBandBulk = kBandCarcassConductance;
    p.gCarcassGas = rg.carcassToGasConductanceWK * size;
    p.gRimGas = rg.rimToGasConductanceWK;
    p.cGas = rg.gasHeatCapacityJK;
    p.cRim = rg.rimHeatCapacityJK;
    p.discRimEmissivity = rg.discToRimEmissivity;
    p.discRimArea = rg.rimBrakeOverlapAreaM2;
    p.discRimConvection = rg.discToRimConvectionWK;
    p.rimAir = rg.rimToAmbientConvectionWK;
    p.surfAir = {sc[0] * size / 3.0, sc[1] * kAirCoolingReference * size / 3.0, quad * size / 3.0};
    p.carcassAir = {th.coreCooling[0] * size, th.coreCooling[1] * size};
    p.road = th.roadConductance.value_or(kRoadConductance) * size;
    p.treadHeatShare = th.slipHeatShare;
    p.fricToBulk = l.fricToSub;
    p.rollToBulk = l.rollToSub;
    p.hysteresis = th.hysteresis;
    p.surfaceHysteresis = th.surfaceHysteresis.value_or(0.0);
    p.rollReference = 0.5 * (peakLo + peakHi);
    p.pressureRollingGain = th.pressureHeat ? rt.data.pressureData.pressureRollingGain.value_or(0.0) : 0.0;
    p.coldPsi = coldPsi;
    p.coldReference = rt.data.pressureData.coldRefC;
    p.stretchPerPsi = rg.carcassVolumeStretchPerPsi;
    p.optimalPsi = rt.data.pressureData.optimalPsi;
    p.cure = rt.v4Cure;
    p.tread.blisterOnset = rt.grain.blisterAbove + kBlisterBandSpread;
    p.tread.blisterRate = 0.0035;
    p.tread.blisterCliff = kBlisterCliff;
    p.tread.blisterCliffLoss = kBlisterCliffLoss;
    p.pad = PadParams::forCompound(compound == BrakeCompoundKind::EnduranceSteel);
    return p;
}

void VehiclePhysics::updateThermal(double dt) {
    const double carSpeedMs = velocity.length();
    for (std::size_t i = 0; i < 4; ++i) {
        updateThermalV4Corner(i, dt, carSpeedMs);
    }
}

void VehiclePhysics::updateThermalV4Corner(std::size_t i, double dt, double carSpeedMs) {
    const double wWetness = wheelWetness(i);
    const std::size_t ai = wheels[i].isFront ? 0 : 1;
    const TyreRuntime& rt = tyreByCompound[tyreIndex].second[ai];
    auto& w = wheels[i];
    const auto& td = rt.data;
    const auto& th = td.thermalData;
    const double v = std::abs(w.vx);
    const WetTyreTraits& traits = td.wetTraits ? *td.wetTraits : kSlickTraits;
    const double heatScale = wetHeatScale(traits, wWetness);
    const double size = rt.thermalSize;
    const auto shares = w.bandLoadShares;
    const double span = v4.stripTimeS[i];
    std::array<double, 3> stripPowerW{};
    if (span > 0.0) {
        for (std::size_t s = 0; s < 3; ++s) {
            stripPowerW[s] = v4.stripEnergyJ[i][s] / span;
        }
    }
    if (th.pressureHeat) {
        const double pRel = w.pressurePsi / td.pressureData.optimalPsi - 1.0;
        const double slideScale = js::max(0.0, 1.0 - th.pressureHeat->slipGain * pRel);
        for (auto& p : stripPowerW) {
            p *= slideScale;
        }
    }
    v4.stripEnergyJ[i] = {};
    v4.stripTimeS[i] = 0.0;
    const double sprayBoost = aeroWake.sprayIntensity;
    const double duct =
        brakeDuctShare * (w.isFront ? brakeDuctScale.front : brakeDuctScale.rear * brakeRearDuctShare);
    std::optional<BrakePadMuCurve> pad;
    if (config.brakes.padMuCurve) {
        pad = BrakePadMuCurve(*config.brakes.padMuCurve);
    }
    const double brakeAirMs = carSpeedMs * v4Wake.coolingAirflowMultiplier;
    const double discWetness = js::min(1.0, wWetness + 0.5 * sprayBoost);
    if (brakeCompound == BrakeCompoundKind::EnduranceSteel) {
        const IronDisc& disc = v4IronDiscs[w.isFront ? 0 : 1];
        const double garageDuct = w.isFront ? brakeDuctScale.front : brakeDuctScale.rear;
        stepIronDiscV4(w.brakeDisc, disc, w.brakeFrictionTorqueNm, std::abs(w.omega), brakeAirMs, ambientC,
                       dt, garageDuct, discWetness, pad);
    } else {
        stepBrakeDiscThermal(w.brakeDisc, w.brakeFrictionTorqueNm, std::abs(w.omega), brakeAirMs, ambientC,
                             dt, brakeCompound, duct, discWetness, pad);
    }
    const TyreHeatParams p = tyreHeatParamsOf(rt, w.coldPressurePsi, brakeCompound);
    auto& c = v4Heat.corners[i];
    c.surf = w.bandTempsC;
    c.bulk = w.bandCarcassTempsC;
    c.carcass = (w.bandCoreTempsC[0] + w.bandCoreTempsC[1] + w.bandCoreTempsC[2]) / 3.0;
    c.gas = w.gasTempC;
    c.rim = w.rimTempC;
    c.grain = w.grainLevel;
    c.blister = w.blisterLevel;
    TyreHeatInput in;
    in.stripPower = stripPowerW;
    in.shares = shares;
    in.fz = w.fz;
    in.wheelSpeed = v;
    in.carSpeed = brakeAirMs;
    in.ambient = ambientC;
    in.track = trackTempC;
    in.heatScale = heatScale;
    in.roadExtra = wetRoadCoolingWK(wWetness, v) * size;
    in.carcassExtra = wetExternalGasCoolingWK(wWetness, v) * size;
    in.rimExtra = kRimWetSprayScale * rimWetEnvironmentCoolingWK(wWetness, v);
    in.discSurface = w.brakeDisc.surfaceTempC;
    in.discCore = w.brakeDisc.coreTempC;
    in.brakePower = std::abs(w.brakeFrictionTorqueNm) * std::abs(w.omega);
    w.pressurePsi = stepTyreHeat(c, p, in, dt);
    w.bandTempsC = c.surf;
    w.bandCarcassTempsC = c.bulk;
    w.bandCoreTempsC = {c.carcass, c.carcass, c.carcass};
    w.gasTempC = c.gas;
    w.rimTempC = c.rim;
    w.blisterLevel = c.blister;
    w.surfaceTempC = shares[0] * w.bandTempsC[0] + shares[1] * w.bandTempsC[1] + shares[2] * w.bandTempsC[2];
    const TyreLayers l = rt.layers;
    const double subCap = l.cSub * size;
    const double coreCap = l.cCore * size;
    w.coreTempC =
        (subCap * (c.bulk[0] + c.bulk[1] + c.bulk[2]) / 3.0 + coreCap * c.carcass) / (subCap + coreCap);
    if (th.tread && v > 2.0 && w.fz > 0.0) {
        advanceBrushGrain(w, rt.peakWindowC, *th.tread, v, w.coreTempC, realism.tyreWearScale, dt);
    }
    c.grain = w.grainLevel;
    const double slipPower = (std::abs(w.fx * w.slipVelX) + std::abs(w.fy * w.vy)) * heatScale;
    advanceWear(w, rt, slipPower, realism.tyreWearScale, wetWearScale(traits, wWetness), inRace, dt);
    w.flatSpotSeverity = v4Heat.flat[i].severity();
    const double k = js::min(1.0, dt * 3.5);
    for (auto& t : w.circumferentialTempsC) {
        const auto ct = static_cast<double>(t);
        t = f32Of(ct + (w.surfaceTempC - ct) * k);
    }
    w.dirtyLevel = advanceTreadDirt(w.dirtyLevel, dirtSurface(w.ground.surface), v, dt, wheelMarbleLevel[i]);
}

void VehiclePhysics::stepCoolant(double dt) {
    double v = js::max(0.0, velocity.dot(ez));
    v *= v4Wake.coolingAirflowMultiplier;
    double open = js::max(0.2, 1.0 + kCoolantRadiatorStep * coolingSteps.radiator);
    if (engineWear) {
        open *= 1.0 - js::min(1.0, js::max(0.0, radiatorBlock));
    }
    double capW = std::numeric_limits<double>::infinity();
    if (config.engine.outputPowerCap) {
        double m = 0.0;
        for (const auto& pt : config.engine.outputPowerCap->curve) {
            m = js::max(m, pt[1]);
        }
        capW = m * 1000.0;
    }
    const double peakW = js::min(peakEnginePowerW, capW);
    const double riseK = kCoolantV4DesignRiseK;
    const double gRef = (kCoolantHeatShare * peakW) / (riseK * 1.45);
    const double g = gRef * open * (0.25 + 0.75 * js::min(1.6, v / 50.0));
    const double heat = kCoolantHeatShare * iceMechanicalPowerW +
                        0.04 * peakW * (rpm() / js::max(1.0, config.gearbox.gears.redlineRpm));
    const double cap = kCoolantCapacityS * gRef;
    coolantTempC += ((heat - g * (coolantTempC - ambientC)) / cap) * dt;
}

double VehiclePhysics::coolantDerate() const {
    if (!coolantModel || coolantTempC <= kCoolantDerateFromC) {
        return 1.0;
    }
    return js::max(0.82, 1.0 - 0.015 * (coolantTempC - kCoolantDerateFromC));
}

} // namespace lcd::v4
