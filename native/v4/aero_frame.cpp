#include "v4/aero_frame.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::v4 {

namespace {

double clampTs(double v, double lo, double hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

bool flat(const Vec3a& n) {
    return n[0] == 0.0 && n[2] == 0.0 && n[1] == 1.0;
}

} // namespace

std::pair<double, Vec3a> axleRoadClearance(const Vec3a& pickup, const WheelRoadContact& wL,
                                           const WheelRoadContact& wR, double gL, double gR) {
    Vec3a n{0.0, 1.0, 0.0};
    if (wL.grounded && wR.grounded) {
        const Vec3a& gl = wL.groundNormal;
        const Vec3a& gr = wR.groundNormal;
        const double nx = gl[0] + gr[0], ny = gl[1] + gr[1], nz = gl[2] + gr[2];
        const double len = jsHypot(nx, ny, nz);
        if (len > 1e-6)
            n = {nx / len, ny / len, nz / len};
    } else if (wL.grounded) {
        n = wL.groundNormal;
    } else if (wR.grounded) {
        n = wR.groundNormal;
    }
    const double gy = 0.5 * (gL + gR);
    if (flat(n))
        return {pickup[1] - gy, n};
    const double gx = 0.5 * (wL.hardpointWorld[0] + wR.hardpointWorld[0]);
    const double gz = 0.5 * (wL.hardpointWorld[2] + wR.hardpointWorld[2]);
    return {(pickup[0] - gx) * n[0] + (pickup[1] - gy) * n[1] + (pickup[2] - gz) * n[2], n};
}

double roadRelativeRollRad(const Vec3a& ex, const Vec3a& nFront, const Vec3a& nRear) {
    const double nx = nFront[0] + nRear[0];
    const double ny = nFront[1] + nRear[1];
    const double nz = nFront[2] + nRear[2];
    if (nx == 0.0 && nz == 0.0)
        return exact::asin(clampTs(ex[1], -1.0, 1.0));
    const double len = jsHypot(nx, ny, nz);
    if (len > 1e-6)
        return exact::asin(clampTs(ex[0] * (nx / len) + ex[1] * (ny / len) + ex[2] * (nz / len), -1.0, 1.0));
    return exact::asin(clampTs(ex[1], -1.0, 1.0));
}

double roadNormalStrutScale(bool grounded, const Vec3a& g, const Vec3a& ey, double upY) {
    if (!grounded || flat(g))
        return 1.0 / upY;
    const double eyDotG = js::max(0.3, ey[0] * g[0] + ey[1] * g[1] + ey[2] * g[2]);
    return g[1] / eyDotG;
}

AeroSideForceParams resolveAeroSideForceParams(const AeroData& aero, const ChassisData& chassis) {
    const double l = chassis.wheelbase;
    const bool hasRearWing =
        std::ranges::any_of(aero.wings, [](const WingData& w) { return w.name == WingName::RearWing; });
    const bool hasFloor = aero.rhMap.has_value() || std::ranges::any_of(aero.wings, [](const WingData& w) {
                              return w.name == WingName::VenturiFloor;
                          });
    const double dragRef = aero.rhMap ? aero.rhMap->cdA : aero.drag > 0.0 ? aero.drag : 0.85;
    const double defaultSlopeArea = clampTs(0.75 * l + 0.45 * dragRef, 1.8, 3.6);
    const double defaultPosZ = hasRearWing && hasFloor ? -0.15 * l : hasRearWing ? -0.11 * l : -0.06 * l;
    AeroSideForceParams p;
    p.slopeArea = aero.sideForceSlopeArea ? js::max(0.0, *aero.sideForceSlopeArea) : defaultSlopeArea;
    p.posZ = aero.sideForcePosZ.value_or(defaultPosZ);
    p.posY = aero.dragCentreY ? js::min(0.25, js::max(-0.1, *aero.dragCentreY * 0.5)) : 0.0;
    return p;
}

std::pair<double, Vec3a> evaluateAeroSideForce(const Vec3a& air, const Vec3a& omega, const Vec3a& ex,
                                               const Vec3a& ey, const Vec3a& ez, double airDensity,
                                               const AeroSideForceParams& params) {
    if (params.slopeArea <= 0.0)
        return {0.0, {}};
    const double vF = air[0] * ez[0] + air[1] * ez[1] + air[2] * ez[2];
    const double vSideBody = air[0] * ex[0] + air[1] * ex[1] + air[2] * ex[2];
    const double rYaw = omega[0] * ey[0] + omega[1] * ey[1] + omega[2] * ey[2];
    const double vSideLocal = vSideBody + rYaw * params.posZ;
    const double vPlaneSq = vF * vF + vSideLocal * vSideLocal;
    if (vPlaneSq < 1.0)
        return {0.0, {}};
    const double vPlane = std::sqrt(vPlaneSq);
    const double sinBeta = vSideLocal / vPlane;
    const double q = 0.5 * airDensity * vPlaneSq;
    const double sideN = -q * params.slopeArea * sinBeta;
    return {sideN, {ex[0] * sideN, ex[1] * sideN, ex[2] * sideN}};
}

WingAeroLagState createWingAeroLagState(std::size_t wingCount) {
    WingAeroLagState s;
    s.wingClA.assign(wingCount, 0.0);
    return s;
}

void resetWingAeroLagState(WingAeroLagState& state) {
    state.initialized = false;
    std::ranges::fill(state.wingClA, 0.0);
    state.bodyFrontClA = 0.0;
    state.bodyRearClA = 0.0;
    state.dragCdA = 0.0;
    state.dragMomentCdAY = 0.0;
}

double convectiveAeroLagAlpha(double h, double wheelbaseM, double airspeedMs) {
    if (std::isnan(h) || h <= 0.0)
        return 0.0;
    const double tau = js::min(0.035, (0.20 * wheelbaseM) / js::max(20.0, airspeedMs));
    return tau > 1e-6 ? 1.0 - exact::exp(-h / tau) : 1.0;
}

double wagnerAeroBlend(double target, double lagged) {
    if (target == lagged)
        return target;
    return kWingAeroAttachedShare * target + (1.0 - kWingAeroAttachedShare) * lagged;
}

} // namespace lcd::v4

namespace lcd::v4 {

namespace {

constexpr double kTowFadeFromMs = 10.0;
constexpr double kTowFadeOverMs = 10.0;

} // namespace

AeroWakeState evaluateAeroWakeDeficit(double myS, double myLatOffsetM, double mySpeedMs,
                                      const std::vector<WakeEmitterCar>& emitters, double trackLengthM,
                                      std::optional<std::size_t> skipIndex, double roadWetness) {
    if (emitters.empty() || mySpeedMs < 8.0 || std::isnan(trackLengthM) || trackLengthM <= 0.0)
        return kCleanAirWakeState;
    double totalDragLoss = 0.0;
    double totalFrontDfLoss = 0.0;
    double totalRearDfLoss = 0.0;
    double peakIntensity = 0.0;
    double totalSpraySq = 0.0;
    for (std::size_t i = 0; i < emitters.size(); ++i) {
        const WakeEmitterCar& lead = emitters[i];
        if (skipIndex == i)
            continue;
        if (std::isnan(lead.speedMs) || lead.speedMs < 10.0)
            continue;
        double ds = std::fmod(lead.sMeters - myS, trackLengthM);
        if (ds < 0.0)
            ds += trackLengthM;
        if (ds < 2.2 || ds > kWakeReachM)
            continue;
        const double dLat = myLatOffsetM - lead.lateralOffsetM;
        const double dLatSq = dLat * dLat;
        const double wakeHalfWidthM = 1.05 + 0.026 * ds;
        const double latGaussian = exact::exp(-dLatSq / (2.0 * wakeHalfWidthM * wakeHalfWidthM));
        const double towHalfWidthM = kTowHalfWidthM + kTowSpread * ds;
        const double towLat = exact::exp(-dLatSq / (2.0 * towHalfWidthM * towHalfWidthM));
        if (towLat < 0.02)
            continue;
        const double speedScale = js::min(1.15, js::max(0.0, (lead.speedMs - 10.0) / 50.0));
        const double towFade = js::min(1.0, js::max(0.0, (lead.speedMs - kTowFadeFromMs) / kTowFadeOverMs));
        const double nearEnvelope = js::min(1.0, (ds - 1.5) / 4.5);
        const double dragDecay = exact::exp(-js::max(0.0, ds - 8.0) / kTowDecayM);
        const double dfDecay = exact::exp(-js::max(0.0, ds - 8.0) / 56.0);
        const double sprayDecay = exact::exp(-js::max(0.0, ds - 6.0) / 68.0);
        const double dragIntensity = nearEnvelope * dragDecay * towLat * towFade;
        const double dfIntensity =
            latGaussian < 0.02 ? 0.0 : nearEnvelope * dfDecay * latGaussian * speedScale;
        const double sprayPlume = latGaussian < 0.02
                                      ? 0.0
                                      : nearEnvelope * sprayDecay * latGaussian *
                                            js::min(1.2, js::max(0.0, (lead.speedMs - 12.0) / 42.0));
        const double drag = kTowDragCut * dragIntensity;
        const double front = 0.28 * dfIntensity;
        const double rear = 0.16 * dfIntensity;
        totalDragLoss += drag * drag;
        totalFrontDfLoss += front * front;
        totalRearDfLoss += rear * rear;
        totalSpraySq += sprayPlume * sprayPlume;
        if (dfIntensity > peakIntensity)
            peakIntensity = dfIntensity;
    }
    const double dragDeficit = js::min(0.26, std::sqrt(totalDragLoss));
    const double frontDfDeficit = js::min(0.32, std::sqrt(totalFrontDfLoss));
    const double rearDfDeficit = js::min(0.20, std::sqrt(totalRearDfLoss));
    const double wet = js::min(1.0, js::max(0.0, finiteOr(roadWetness, 0.0)));
    AeroWakeState s;
    s.dragMultiplier = 1.0 - dragDeficit;
    s.frontDownforceMultiplier = 1.0 - frontDfDeficit;
    s.rearDownforceMultiplier = 1.0 - rearDfDeficit;
    s.totalDownforceMultiplier = 0.46 * s.frontDownforceMultiplier + 0.54 * s.rearDownforceMultiplier;
    s.copFrontShiftPct = -100.0 * (frontDfDeficit - rearDfDeficit) * 0.25;
    s.wakeIntensity = js::min(1.0, peakIntensity);
    s.sprayIntensity = wet > 0.0 ? js::min(1.0, std::sqrt(totalSpraySq) * wet) : 0.0;
    return s;
}

double evaluateRollAeroFactor(double rollRad) {
    const double r = js::min(0.12, std::fabs(rollRad));
    return js::max(0.86, 1.0 - 1.8 * r * r);
}

void computeRelativeAirspeed(double vxBodyMs, double vyBodyMs, double carHeadingRad, double windWorldXMs,
                             double windWorldZMs, RelativeAirspeed& out) {
    double vx = vxBodyMs;
    double vy = vyBodyMs;
    if (windWorldXMs != 0.0 || windWorldZMs != 0.0) {
        const double s = exact::sin(carHeadingRad);
        const double c = exact::cos(carHeadingRad);
        vx -= windWorldXMs * s + windWorldZMs * c;
        vy -= windWorldXMs * c - windWorldZMs * s;
    }
    const double airspeedSq = vx * vx + vy * vy;
    const double airspeedMs = std::sqrt(airspeedSq);
    out.vxAirMs = vx;
    out.vyAirMs = vy;
    out.airspeedMs = airspeedMs;
    out.airspeedSq = airspeedSq;
    out.aeroBetaRad = airspeedMs > 1.0 ? exact::atan2(vy, std::fabs(vx)) : 0.0;
}

} // namespace lcd::v4
