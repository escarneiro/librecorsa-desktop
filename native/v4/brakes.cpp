#include "v4/brakes.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <numbers>

namespace lcd::v4 {

namespace {

double clampTs(double x, double lo, double hi) {
    return x < lo ? lo : x > hi ? hi : x;
}

constexpr double kRaceCaliperTorqueNm = 2400.0;
constexpr double kMinPeakX = 0.02;
constexpr double kMinDriveDenom = 0.25;
constexpr double kAbsHoldExcessDecelRadS2 = 18.0;
constexpr double kAbsRecoverExcessAccelRadS2 = 24.0;
constexpr double kAbsHoldBandMin = 0.008;
constexpr double kAbsHoldBandShare = 0.14;

} // namespace

BrakeHydraulicParams resolveBrakeHydraulicParams(const BrakesData& brakes) {
    if (brakes.brakeByWire != false)
        return kBbwHydraulicParams;
    if (brakes.maxTorqueNm < kRaceCaliperTorqueNm)
        return kRoadHydraulicParams;
    return kRaceHydraulicParams;
}

double stepWheelHydraulicPressure(double currentP, double targetP, bool absModulating,
                                  const BrakeHydraulicParams& params, double h) {
    const double tgt = clampTs(targetP, 0.0, 1.0);
    if (!(h > 0.0))
        return clampTs(currentP, 0.0, 1.0);
    const bool rising = tgt >= currentP;
    const double tau = absModulating ? (rising ? params.absBuildLagS : params.absDumpLagS)
                                     : (rising ? params.buildLagS : params.releaseLagS);
    const double alpha = tau > 1e-6 ? 1.0 - exact::exp(-h / tau) : 1.0;
    const double next = currentP + (tgt - currentP) * alpha;
    if (tgt <= 0.0 && next < 1e-4)
        return 0.0;
    return clampTs(next, 0.0, 1.0);
}

double brushPeakBrakeSlipRatio(double tanPeak, double longStiffnessMult) {
    const double peakX = js::max(kMinPeakX, tanPeak / js::max(0.1, longStiffnessMult));
    return peakX / (1.0 + peakX);
}

double brushPeakDriveSlipRatio(double tanPeak, double longStiffnessMult) {
    const double peakX = js::max(kMinPeakX, tanPeak / js::max(0.1, longStiffnessMult));
    return peakX / js::max(kMinDriveDenom, 1.0 - peakX);
}

double absWheelSlip(double slipRatio, double fz, double vx, double omega, double rollingRadius) {
    const double ofTyre = -slipRatio;
    if (fz > 0.0 || vx <= 1.0)
        return ofTyre;
    return js::max(ofTyre, js::min(1.0, 1.0 - omega * rollingRadius / vx));
}

double lowGripSlipScale(double gripState) {
    const double g = clampTs(finiteOr(gripState, 1.0), 0.05, 1.0);
    if (g >= 0.92)
        return 1.0;
    const double u = clampTs((0.92 - g) / 0.77, 0.0, 1.0);
    return 1.0 - 0.24 * u;
}

double computeAbsWheelTarget(const AbsTargetInput& in) {
    const double peak = js::max(0.02, in.peakBrakeSlip);
    const double nom = js::max(0.02, in.nominalPeakBrakeSlip);
    const double lg = lowGripSlipScale(in.gripState);
    double base = 0.0;
    if (in.mapShare) {
        base = peak * *in.mapShare * lg;
    } else {
        const double dryOverPeak = in.tableTarget / nom;
        if (dryOverPeak > 1.05 && in.gripState < 0.9) {
            const double wetBlend = clampTs((0.9 - in.gripState) / 0.35, 0.0, 1.0);
            const double effOverPeak = 1.05 + (dryOverPeak - 1.05) * (1.0 - 0.65 * wetBlend);
            base = peak * effOverPeak * lg;
        } else if (peak < nom) {
            const double scaled = (in.tableTarget * peak) / (peak + (1.0 - peak / nom) * in.tableTarget);
            base = scaled * lg;
        } else {
            base = in.tableTarget * (peak / nom) * lg;
        }
    }
    return js::max(0.015, base * in.rearLatGuard);
}

void stepAbsChannelValve(const AbsChannelStepInput& in, AbsChannelStepOut& out) {
    const bool belowGate = in.decelGateShare && in.slipLock < *in.decelGateShare * in.effTarget;
    const double wheelDecel = js::max(0.0, -in.wheelAccelRadS2);
    const double decelAnticipation =
        belowGate ? 0.0 : ((wheelDecel * in.rollingRadiusM) / js::max(8.0, in.speedMs)) * in.absAnticipationS;
    const double lock = in.slipLock + decelAnticipation;
    double excessAccel = in.wheelAccelRadS2 + in.carDecelRadS2;
    if (belowGate)
        excessAccel = js::max(0.0, excessAccel);
    const double holdShare = in.holdBandShare.value_or(kAbsHoldBandShare);
    const double holdBand = js::max(kAbsHoldBandMin, holdShare * in.effTarget);
    const double effFloor =
        in.absFloor < 0.5 ? in.absFloor * clampTs(in.gripState * 1.5, 0.12, 1.0) : in.absFloor;
    const bool spinningUp = excessAccel > kAbsRecoverExcessAccelRadS2;
    if (lock > in.effTarget && !spinningUp) {
        const double want = js::max(effFloor, 1.0 - (lock - in.effTarget) * in.absGain);
        if (want < in.currentCut) {
            const double dumpAlpha = 1.0 - exact::exp(-in.absRateHz * in.absApplyShare * in.h);
            out.cut = clampTs(in.currentCut + (want - in.currentCut) * dumpAlpha, effFloor, 1.0);
            out.phase = AbsValvePhase::Dump;
        } else {
            out.cut = in.currentCut;
            out.phase = AbsValvePhase::Hold;
        }
        return;
    }
    if (!spinningUp && in.currentCut < 0.999 &&
        (in.slipLock > in.effTarget - holdBand || excessAccel < -kAbsHoldExcessDecelRadS2)) {
        out.cut = in.currentCut;
        out.phase = AbsValvePhase::Hold;
        return;
    }
    const double recoveryScale = spinningUp && in.slipLock > in.effTarget * 0.85 ? 0.6 : 1.0;
    const double buildRate = in.absRateHz * in.absReleaseShare * in.reapplyScale * recoveryScale;
    const double buildAlpha = 1.0 - exact::exp(-buildRate * in.h);
    const double next = in.currentCut + (1.0 - in.currentCut) * buildAlpha;
    out.cut = next > 0.9995 ? 1.0 : clampTs(next, 0.0, 1.0);
    out.phase = AbsValvePhase::Build;
}

double absSolenoidPulseFactor(double phase01, double duty, double depth) {
    if (!(depth > 0.0) || !(duty > 0.0) || phase01 < 0.0 || phase01 >= duty)
        return 1.0;
    const double u = phase01 / duty;
    return clampTs(1.0 - depth * exact::sin(std::numbers::pi * u), 0.15, 1.0);
}

void computeTcDynamicPeak(double tcBaseTarget, double liveDriveL, double liveDriveR, double nomDriveL,
                          double nomDriveR, double gripL, double gripR, double peakSaL, double peakSaR,
                          double fallbackSaRad, TcDynamicPeakOut& out) {
    const double nom = js::max(0.03, 0.5 * (nomDriveL + nomDriveR));
    const double liveMin = js::min(liveDriveL, liveDriveR);
    const double liveMean = 0.5 * (liveDriveL + liveDriveR);
    const double live = js::max(0.025, 0.65 * liveMin + 0.35 * liveMean);
    const double minGrip = js::min(gripL, gripR);
    const double lg = lowGripSlipScale(minGrip);
    const double peakRatio = clampTs(live / nom, 0.3, 1.15);
    const double headroomScale = js::min(1.0, (0.85 * live) / js::max(0.03, tcBaseTarget));
    out.targetScale = js::max(peakRatio, headroomScale) * lg;
    out.peakDriveSlip = live;
    const double sa = peakSaL > 0.0 && peakSaR > 0.0 ? js::min(peakSaL, peakSaR) : fallbackSaRad;
    out.peakSlipAngleRad = js::max(0.05, sa);
}

// brake_physics.rs

namespace {

double discWearMmPerMj(BrakeCompoundKind compound) {
    switch (compound) {
    case BrakeCompoundKind::CarbonCeramic:
        return 0.008;
    case BrakeCompoundKind::EnduranceCarbon:
        return 0.0011;
    case BrakeCompoundKind::EnduranceSteel:
        break;
    }
    return 0.0016;
}

double padCurveAt(BrakePadMuCurve curve, double tempC) {
    const std::size_t n = curve.size();
    if (tempC <= curve[0][0])
        return curve[0][1];
    if (n == 1 || tempC >= curve[n - 1][0])
        return curve[n - 1][1];
    std::size_t i = 1;
    while (curve[i][0] < tempC)
        ++i;
    const auto [x0, y0] = curve[i - 1];
    const auto [x1, y1] = curve[i];
    return y0 + ((y1 - y0) * (tempC - x0)) / (x1 - x0);
}

constexpr double kStefanBoltzmann = 5.670374419e-8;
constexpr double kKelvinB = 273.15;

double sigmoid(double x) {
    if (x >= 12.0)
        return 1.0;
    if (x <= -12.0)
        return 0.0;
    return 1.0 / (1.0 + exact::exp(-x));
}

} // namespace

bool isCarbonBrake(BrakeCompoundKind compound) {
    return compound != BrakeCompoundKind::EnduranceSteel;
}

double defaultDiscThicknessMm(BrakeCompoundKind compound, bool front) {
    return compound == BrakeCompoundKind::EnduranceSteel && front ? 38.0 : 32.0;
}

BrakeDiscState createBrakeDiscState(double initialTempC, BrakeCompoundKind compound,
                                    std::optional<BrakePadMuCurve> padCurve, double thicknessMm) {
    BrakeDiscState s;
    s.surfaceTempC = initialTempC;
    s.coreTempC = initialTempC;
    s.padGlazingFactor = 0.0;
    s.muFactor = evaluateBrakePadMuFactor(initialTempC, compound, 0.0, padCurve);
    s.discThicknessMm = thicknessMm;
    s.initialThicknessMm = thicknessMm;
    return s;
}

void resetBrakeDiscState(BrakeDiscState& state, double tempC, BrakeCompoundKind compound,
                         std::optional<BrakePadMuCurve> padCurve, double thicknessMm) {
    state.surfaceTempC = tempC;
    state.coreTempC = tempC;
    state.padGlazingFactor = 0.0;
    state.discThicknessMm = thicknessMm;
    state.initialThicknessMm = thicknessMm;
    state.muFactor = evaluateBrakePadMuFactor(tempC, compound, 0.0, padCurve);
}

double evaluateBrakePadMuFactor(double surfaceTempC, BrakeCompoundKind compound, double padGlazingFactor,
                                std::optional<BrakePadMuCurve> padCurve) {
    const double glazePenalty = 1.0 - 0.15 * js::max(0.0, js::min(1.0, padGlazingFactor));
    if (padCurve && !padCurve->empty())
        return padCurveAt(*padCurve, surfaceTempC) * glazePenalty;
    switch (compound) {
    case BrakeCompoundKind::CarbonCeramic: {
        const double coldRamp = 0.78 + 0.22 * sigmoid((surfaceTempC - 90.0) / 22.0);
        const double hotFade = 1.0 - 0.40 * sigmoid((surfaceTempC - 1030.0) / 42.0);
        const double raw = js::min(1.0, coldRamp * hotFade * 1.004);
        return js::max(0.55, raw * glazePenalty);
    }
    case BrakeCompoundKind::EnduranceCarbon: {
        const double coldRamp = 0.4 + 0.6 * sigmoid((surfaceTempC - 155.0) / 52.0);
        const double hotFade = 1.0 - 0.45 * sigmoid((surfaceTempC - 980.0) / 38.0);
        const double raw = js::min(1.0, coldRamp * hotFade * 1.006);
        return js::max(0.4, raw * glazePenalty);
    }
    case BrakeCompoundKind::EnduranceSteel:
        break;
    }
    const double coldRamp = 0.78 + 0.22 * sigmoid((surfaceTempC - 48.0) / 14.0);
    const double hotFade = 1.0 - 0.42 * sigmoid((surfaceTempC - 790.0) / 36.0);
    const double raw = js::min(1.0, coldRamp * hotFade * 1.003);
    return js::max(0.55, raw * glazePenalty);
}

void stepBrakeDiscThermal(BrakeDiscState& state, double frictionTorqueNm, double wheelOmegaRadS,
                          double carSpeedMs, double ambientC, double dt, BrakeCompoundKind compound,
                          double coolingScale, double wetness, std::optional<BrakePadMuCurve> padCurve) {
    const bool carbon = isCarbonBrake(compound);
    const double massShare = js::max(0.65, state.discThicknessMm / js::max(1e-6, state.initialThicknessMm));
    const double cSurface = (carbon ? 1150.0 : 2100.0) * massShare;
    const double cCore = (carbon ? 1450.0 : 3600.0) * massShare;
    const double gSurfCore = carbon ? 160.0 : 220.0;
    const double brakePowerW = js::max(0.0, frictionTorqueNm) * std::fabs(wheelOmegaRadS);
    const double v = std::fabs(carSpeedMs);
    const double wetSpray = 1.0 + 0.38 * js::min(1.0, js::max(0.0, wetness));
    const double hSurf = (carbon ? 6.0 + 0.55 * v : 10.0 + 1.35 * v) * coolingScale * wetSpray;
    const double hCore = (carbon ? 8.0 + 0.7 * v : 14.0 + 1.65 * v) * coolingScale * wetSpray;
    const double emissivity = carbon ? 0.88 : 0.78;
    const double discAreaM2 = carbon ? 0.135 : 0.165;
    const double tSurfK = js::max(250.0, state.surfaceTempC + kKelvinB);
    const double tAmbK = js::max(250.0, ambientC + kKelvinB);
    const double qRadW = emissivity * kStefanBoltzmann * discAreaM2 *
                         (tSurfK * tSurfK * tSurfK * tSurfK - tAmbK * tAmbK * tAmbK * tAmbK);
    const double qCondW = gSurfCore * (state.surfaceTempC - state.coreTempC);
    const double qConvSurfW = hSurf * (state.surfaceTempC - ambientC);
    const double qConvCoreW = hCore * (state.coreTempC - ambientC);
    const double dSurf = ((0.62 * brakePowerW - qCondW - qConvSurfW - qRadW) / cSurface) * dt;
    const double dCore = ((0.38 * brakePowerW + qCondW - qConvCoreW) / cCore) * dt;
    const double maxTemp = carbon ? 1280.0 : 1020.0;
    state.surfaceTempC = js::max(ambientC, js::min(maxTemp, state.surfaceTempC + dSurf));
    state.coreTempC = js::max(ambientC, js::min(maxTemp, state.coreTempC + dCore));
    discWearAndGlaze(state, compound, brakePowerW, dt);
    state.muFactor = evaluateBrakePadMuFactor(state.surfaceTempC, compound, state.padGlazingFactor, padCurve);
}

void discWearAndGlaze(BrakeDiscState& state, BrakeCompoundKind compound, double brakePowerW, double dt) {
    if (brakePowerW > 0.0) {
        const double wearPerMj =
            discWearMmPerMj(compound) * (1.0 + 1.8 * sigmoid((state.surfaceTempC - 720.0) / 90.0));
        state.discThicknessMm = js::max(0.0, state.discThicknessMm - wearPerMj * brakePowerW * dt * 1e-6);
    }
    const double glazeThresholdC = isCarbonBrake(compound) ? 980.0 : 750.0;
    if (state.surfaceTempC > glazeThresholdC && brakePowerW > 15'000.0) {
        const double excess = (state.surfaceTempC - glazeThresholdC) / 200.0;
        state.padGlazingFactor = js::min(1.0, state.padGlazingFactor + excess * 0.025 * dt);
    }
}

double computeDynamicBrakeMigration(double baseFrontBias, double brakePedal, double migrationRange,
                                    double rampStart, double exponent) {
    const double pedal = js::max(0.0, js::min(1.0, brakePedal));
    const double lin =
        rampStart > 0.0 ? js::max(0.0, (pedal - rampStart) / js::max(1e-6, 1.0 - rampStart)) : pedal;
    const double p = exponent == 1.0 ? lin : jsPow(lin, exponent);
    return js::max(0.35, js::min(0.75, baseFrontBias + migrationRange * p));
}

} // namespace lcd::v4
