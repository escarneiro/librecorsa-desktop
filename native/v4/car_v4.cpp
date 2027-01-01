#include "v4/car_v4.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <numbers>

namespace lcd::v4 {

MassV4 massV4(const ChassisData& ch, MassFigures figures, double fuelKg, const std::array<double, 2>& radiusM,
              double raisedM) {
    const double total = ch.totalMassKg;
    const std::array<double, 2> m{2.0 * ch.unsprungMassFront, 2.0 * ch.unsprungMassRear};
    const std::array<double, 2> y{radiusM[0] - ch.cgHeight, radiusM[1] - ch.cgHeight};
    const std::array<double, 2> z{ch.wheelbase * (1.0 - ch.frontWeightFraction),
                                  -ch.wheelbase * ch.frontWeightFraction};
    const std::array<double, 2> x{0.5 * ch.trackWidthFront, 0.5 * ch.trackWidthRear};
    const double sprung = total - m[0] - m[1];
    const std::array<double, 2> hubMoment{m[0] * y[0] + m[1] * y[1], m[0] * z[0] + m[1] * z[1]};
    const std::array<double, 2> c =
        figures.wholeCarBalance ? std::array<double, 2>{-hubMoment[0] / sprung, -hubMoment[1] / sprung}
                                : std::array<double, 2>{0.0, 0.0};
    const std::array<double, 2> yNow{y[0] - raisedM, y[1] - raisedM};
    const double hubXx = m[0] * x[0] * x[0] + m[1] * x[1] * x[1];
    const double hubYy = m[0] * yNow[0] * yNow[0] + m[1] * yNow[1] * yNow[1];
    const double hubZz = m[0] * z[0] * z[0] + m[1] * z[1] * z[1];
    const ChassisInertia& i = ch.inertia;
    double pitch = 0.0, yaw = 0.0, roll = 0.0;
    switch (figures.inertia) {
    case InertiaFigure::Body: {
        const double share = sprung / total;
        pitch = i.pitch * share + sprung * (c[0] * c[0] + c[1] * c[1]) + hubYy;
        yaw = i.yaw * share + sprung * c[1] * c[1] + hubXx + hubZz;
        roll = i.roll * share + sprung * c[0] * c[0] + hubYy;
        break;
    }
    case InertiaFigure::WholeCar: {
        const std::array<double, 2> d{(sprung * c[0] + hubMoment[0]) / total,
                                      (sprung * c[1] + hubMoment[1]) / total};
        pitch = i.pitch + total * (d[0] * d[0] + d[1] * d[1]) - hubZz;
        yaw = i.yaw + total * d[1] * d[1];
        roll = i.roll + total * d[0] * d[0] - hubXx;
        break;
    }
    case InertiaFigure::BodyWithHubYaw:
        pitch = i.pitch + hubYy;
        yaw = i.yaw;
        roll = i.roll + hubYy;
        break;
    }
    const std::array<double, 2> tank =
        ch.fuelTank ? std::array<double, 2>{ch.fuelTank->y, ch.fuelTank->z} : std::array<double, 2>{0.0, 0.0};
    MassV4 out;
    out.sprung = {sprung * c[0] + fuelKg * tank[0], sprung * c[1] + fuelKg * tank[1]};
    out.hubs = {{{m[0] * yNow[0], m[0] * z[0]}, {m[1] * yNow[1], m[1] * z[1]}}};
    out.inertia = {pitch + fuelKg * (tank[0] * tank[0] + tank[1] * tank[1]), yaw + fuelKg * tank[1] * tank[1],
                   roll + fuelKg * tank[0] * tank[0]};
    return out;
}

namespace {

constexpr double kDecelSlewMs3 = 200.0;
constexpr double kClutchInS = 0.05;
constexpr std::array<double, 2> kFadeMs{1.0, 3.0};

} // namespace

double EngineSpin::step(double h, const SpinInput& inp) {
    const double most = kDecelSlewMs3 * h;
    slowingMs2 += js::max(-most, js::min(most, js::max(0.0, inp.decelMs2) - slowingMs2));
    clutchIn = js::min(inp.clutch, clutchIn + h / kClutchInS);
    const double t = js::max(0.0, js::min(1.0, (inp.forwardMs - kFadeMs[0]) / (kFadeMs[1] - kFadeMs[0])));
    const double fade = t * t * (3.0 - 2.0 * t);
    return fade * clutchIn * inp.engineInertia * inp.ratio * inp.ratio * slowingMs2 /
           js::max(0.1, inp.radiusM);
}

double rearDiscNm(double demand, double driveline, double spin) {
    return js::max(0.0, js::min(kMaxOverDemand * demand, demand - driveline + spin));
}

double absHold(double brake, const std::array<double, 2>& scale, const std::array<double, 2>& pressure) {
    const auto of = [&](std::size_t i) {
        return scale[i] < 0.999 ? js::max(0.0, js::min(1.0, pressure[i] / js::max(1e-3, brake))) : 1.0;
    };
    return js::min(of(0), of(1));
}

namespace {

constexpr double kRad2Deg = 180.0 / std::numbers::pi;
constexpr std::array<std::array<double, 2>, 8> kTotalSide{{{15.0, 1.0},
                                                           {20.0, 1.32},
                                                           {30.0, 2.02},
                                                           {40.0, 2.53},
                                                           {50.0, 2.74},
                                                           {60.0, 2.85},
                                                           {75.0, 2.93},
                                                           {90.0, 2.93}}};

double totalSide(double yawDeg) {
    for (std::size_t k = 0; k + 1 < kTotalSide.size(); ++k) {
        const auto& a = kTotalSide[k];
        const auto& b = kTotalSide[k + 1];
        if (yawDeg <= b[0])
            return a[1] + (b[1] - a[1]) * (yawDeg - a[0]) / (b[0] - a[0]);
    }
    return kTotalSide.back()[1];
}

} // namespace

double airYawRad(double vF, double vSide) {
    const bool along = std::fabs(vF) > 1.0;
    if (!along && vF * vF + vSide * vSide <= 1.0)
        return 0.0;
    const double yaw = exact::atan2(vSide, std::fabs(vF));
    return along || pastEdge(yaw) ? yaw : 0.0;
}

SidePastEdge sidePastEdge(double yawRad, double edgeSideN, double edgeDragN, double dragN, double edgeZ,
                          double midZ) {
    const double yaw = std::fabs(yawRad);
    const double deg = yaw * kRad2Deg;
    const double total = totalSide(deg) * (edgeSideN + edgeDragN * kSinEdge);
    const double side = total - dragN * exact::sin(yaw);
    const double toMid = (yaw - kYawMaxRad) / (std::numbers::pi / 2.0 - kYawMaxRad);
    return {side > 0.0 ? side : 0.0, edgeZ + (midZ - edgeZ) * toMid};
}

namespace {

constexpr double kKelvin = 273.15;
constexpr double kStefanBoltzmann = 5.670374419e-8;
constexpr double kDiscHeatShare = 0.9;
constexpr double kIronDensity = 7200.0;
constexpr double kRingInnerRatio = 0.6;
constexpr double kRefVentedMassKg = 7.07;
constexpr double kRefVentedDiameterM = 0.355;
constexpr double kRefVentedThicknessM = 0.032;
constexpr double kVaneCount = 36.0;
constexpr double kVaneFill = 0.25;
constexpr double kCheekShare = 0.25;
constexpr double kPumpCoeff = 0.0158;
constexpr double kGSurfCoreDefault = 220.0;
constexpr double kEmissivity = 0.78;
constexpr std::array<std::array<double, 3>, 14> kAirNuK{{
    {0.0, 13.28, 24.36},
    {25.0, 15.52, 26.24},
    {50.0, 17.88, 28.08},
    {100.0, 22.97, 31.62},
    {150.0, 28.51, 35.00},
    {200.0, 34.47, 38.25},
    {300.0, 47.54, 44.41},
    {412.0, 63.82, 50.92},
    {500.0, 77.72, 55.79},
    {600.0, 94.62, 61.14},
    {700.0, 112.6, 66.32},
    {800.0, 131.7, 71.35},
    {900.0, 151.7, 76.26},
    {1000.0, 172.7, 81.08},
}};
constexpr std::array<std::array<double, 2>, 10> kAirPr{{
    {0.0, 0.711},
    {25.0, 0.707},
    {50.0, 0.705},
    {100.0, 0.701},
    {150.0, 0.699},
    {200.0, 0.698},
    {250.0, 0.699},
    {300.0, 0.702},
    {327.0, 0.703},
    {427.0, 0.703},
}};

struct Air {
    double nu;
    double k;
    double pr;
};

Air air(double tC) {
    const double t = js::max(kAirNuK.front()[0], js::min(kAirNuK.back()[0], tC));
    double nu = kAirNuK[0][1], k = kAirNuK[0][2];
    for (std::size_t i = 0; i + 1 < kAirNuK.size(); ++i) {
        const auto& a = kAirNuK[i];
        const auto& b = kAirNuK[i + 1];
        if (t <= b[0]) {
            const double f = (t - a[0]) / (b[0] - a[0]);
            nu = a[1] + f * (b[1] - a[1]);
            k = a[2] + f * (b[2] - a[2]);
            break;
        }
    }
    const double tp = js::max(kAirPr.front()[0], js::min(kAirPr.back()[0], tC));
    double pr = kAirPr[0][1];
    for (std::size_t i = 0; i + 1 < kAirPr.size(); ++i) {
        const auto& a = kAirPr[i];
        const auto& b = kAirPr[i + 1];
        if (tp <= b[0]) {
            pr = a[1] + (tp - a[0]) / (b[0] - a[0]) * (b[1] - a[1]);
            break;
        }
    }
    return {nu * 1e-6, k * 1e-3, pr};
}

double ironCp(double tC) {
    const double t = js::max(25.0, js::min(500.0, tC));
    return 650.0 + (820.0 - 650.0) * (t - 25.0) / 475.0;
}

} // namespace

IronDisc IronDisc::of(const BrakeDiscSize& s) {
    const double d = s.diameterMm * 1e-3;
    const double t = s.thicknessMm * 1e-3;
    const double di = kRingInnerRatio * d;
    const double ring = std::numbers::pi / 4.0 * (d * d - di * di);
    IronDisc out;
    out.massKg = s.vented ? kRefVentedMassKg * (d / kRefVentedDiameterM) * (d / kRefVentedDiameterM) *
                                (t / kRefVentedThicknessM)
                          : kIronDensity * ring * t;
    out.faceAreaM2 = 2.0 * ring + std::numbers::pi * d * t;
    out.vaneLengthM = 0.5 * (d - di);
    if (s.vented) {
        const double hc = t * (1.0 - 2.0 * kCheekShare);
        const double w = std::numbers::pi * 0.5 * (d + di) / kVaneCount * (1.0 - kVaneFill);
        out.vaneAreaM2 = 2.0 * ring * (1.0 - kVaneFill) + 2.0 * kVaneCount * hc * out.vaneLengthM;
        out.vaneHydraulicDiameterM = 4.0 * w * hc / (2.0 * (w + hc));
    }
    const double dd = kDefaultFrontDisc.diameterMm * 1e-3;
    const double ringDefault = std::numbers::pi / 4.0 * dd * dd * (1.0 - kRingInnerRatio * kRingInnerRatio);
    out.gSurfCoreWk = kGSurfCoreDefault * (ring / ringDefault) * (kDefaultFrontDisc.thicknessMm * 1e-3 / t);
    out.diameterM = d;
    out.ringInnerM = di;
    out.vented = s.vented;
    out.duct = js::max(0.0, s.duct.value_or(1.0));
    return out;
}

double IronDisc::faceH(double v, double filmC) const {
    const Air a = air(filmC);
    const double re = js::max(0.0, v) * diameterM / a.nu;
    const double nuD = re < 2.4e5 ? 0.70 * jsPow(re, 0.55) : 0.04 * jsPow(re, 0.8);
    return nuD * a.k / diameterM;
}

double IronDisc::vaneInletSpeed(double omega, double vDuct) const {
    const double rpm = std::fabs(omega) * 60.0 / (2.0 * std::numbers::pi);
    const double vPump = kPumpCoeff * rpm * std::sqrt(diameterM * diameterM - ringInnerM * ringInnerM);
    return std::sqrt(vPump * vPump + vDuct * vDuct);
}

double IronDisc::vaneH(double vIn, double filmC) const {
    const Air a = air(filmC);
    const double dh = vaneHydraulicDiameterM;
    const double vMean = 0.5 * vIn * (1.0 + ringInnerM / diameterM);
    const double re = js::max(0.0, vMean) * dh / a.nu;
    const double ratio = dh / vaneLengthM;
    if (re < 1e4)
        return 1.86 * jsPow(re * a.pr, 1.0 / 3.0) * jsPow(ratio, 1.0 / 3.0) * a.k / dh;
    return 0.023 * (1.0 + jsPow(ratio, 0.67)) * jsPow(re, 0.8) * jsPow(a.pr, 0.33) * a.k / dh;
}

void stepIronDiscV4(BrakeDiscState& state, const IronDisc& disc, double frictionTorqueNm,
                    double wheelOmegaRadS, double airSpeedMs, double ambientC, double dt, double garageDuct,
                    double wetness, std::optional<BrakePadMuCurve> padCurve) {
    const BrakeCompoundKind compound = BrakeCompoundKind::EnduranceSteel;
    const double massShare = js::max(0.65, state.discThicknessMm / js::max(1e-6, state.initialThicknessMm));
    const double cTotal = disc.massKg * ironCp(0.5 * (state.surfaceTempC + state.coreTempC)) * massShare;
    const double cSurface = cTotal * (2100.0 / 5700.0);
    const double cCore = cTotal * (3600.0 / 5700.0);
    const double brakePowerW = js::max(0.0, frictionTorqueNm) * std::fabs(wheelOmegaRadS);
    const double discPowerW = kDiscHeatShare * brakePowerW;
    const double v = std::fabs(airSpeedMs);
    const double wetSpray = 1.0 + 0.38 * js::min(1.0, js::max(0.0, wetness));
    const double vDuct = disc.duct * js::max(0.0, garageDuct) * v;
    const double filmSurf = 0.5 * (state.surfaceTempC + ambientC);
    const double filmCore = 0.5 * (state.coreTempC + ambientC);
    const double vFace = disc.vented ? v : std::sqrt(v * v + vDuct * vDuct);
    const double gFace = disc.faceH(vFace, filmSurf) * disc.faceAreaM2 * wetSpray;
    const double gVane = disc.vented ? disc.vaneH(disc.vaneInletSpeed(wheelOmegaRadS, vDuct), filmCore) *
                                           disc.vaneAreaM2 * wetSpray
                                     : 0.0;
    const double tSurfK = js::max(250.0, state.surfaceTempC + kKelvin);
    const double tAmbK = js::max(250.0, ambientC + kKelvin);
    const double qRadW = kEmissivity * kStefanBoltzmann * disc.faceAreaM2 *
                         (tSurfK * tSurfK * tSurfK * tSurfK - tAmbK * tAmbK * tAmbK * tAmbK);
    const double qCondW = disc.gSurfCoreWk * (state.surfaceTempC - state.coreTempC);
    const double qConvSurfW = gFace * (state.surfaceTempC - ambientC);
    const double qConvCoreW = gVane * (state.coreTempC - ambientC);
    const double dSurf = ((0.62 * discPowerW - qCondW - qConvSurfW - qRadW) / cSurface) * dt;
    const double dCore = ((0.38 * discPowerW + qCondW - qConvCoreW) / cCore) * dt;
    state.surfaceTempC = js::max(ambientC, js::min(1020.0, state.surfaceTempC + dSurf));
    state.coreTempC = js::max(ambientC, js::min(1020.0, state.coreTempC + dCore));
    discWearAndGlaze(state, compound, brakePowerW, dt);
    state.muFactor = evaluateBrakePadMuFactor(state.surfaceTempC, compound, state.padGlazingFactor, padCurve);
}

namespace {

constexpr double kWakeTeleportM = 25.0;
constexpr double kWakeRadiusM = 1.05;
constexpr double kWakeSpread = 0.026;
constexpr double kTowRadiusM = 1.35;
constexpr double kTowSpreadV4 = 0.03;
constexpr double kTowDecayMV4 = 46.0;
constexpr double kDfDecayM = 56.0;
constexpr double kSprayDecayM = 68.0;
constexpr double kTowDragCutV4 = 0.22;
constexpr double kFrontDfLoss = 0.28;
constexpr double kRearDfLoss = 0.16;
constexpr double kDragDeficitCap = 0.26;
constexpr double kFrontDfCap = 0.32;
constexpr double kRearDfCap = 0.20;
constexpr double kCoolingLoss = 0.40;
constexpr double kCoolingFloor = 0.65;
constexpr double kCdARef = 1.3;
constexpr double kClARef = 4.0;
constexpr double kWakeMinGapM = 2.2;
constexpr double kDirtyAirFromM = 8.0;
constexpr double kDfFrontShare = 0.46;

} // namespace

double DirtyAirV4::loss(double ds) const {
    return loss10m * exact::exp(-(js::max(kDirtyAirFromM, ds) - 10.0) / decayM);
}

std::array<double, 2> DirtyAirV4::split(double loss) {
    const double k = loss / (kDfFrontShare * kFrontDfLoss + (1.0 - kDfFrontShare) * kRearDfLoss);
    return {kFrontDfLoss * k, kRearDfLoss * k};
}

void LagrangianWakeTrail::step(const WakeEmitterV4& e, const std::array<double, 2>& wind, double dt) {
    if (live) {
        const double dx = e.x - emitter.x;
        const double dz = e.z - emitter.z;
        if (dx * dx + dz * dz > kWakeTeleportM * kWakeTeleportM)
            clear();
    }
    const double wx = finiteOr(wind[0], 0.0), wz = finiteOr(wind[1], 0.0);
    for (std::size_t k = 0; k < count; ++k) {
        WakeParcel& p = nodes[(head + 2 * kWakeNodes - 1 - k) % kWakeNodes];
        p.x += wx * dt;
        p.z += wz * dt;
        p.ageS += dt;
        p.rM = kWakeRadiusM + kWakeSpread * p.speedMs * p.ageS;
    }
    emitter = e;
    live = true;
    if (steps % kWakeEmitSteps == 0) {
        nodes[head] = {e.x, e.z, e.fwdX, e.fwdZ, e.speedMs, 0.0, kWakeRadiusM, e.cdA, e.clA};
        head = (head + 1) % kWakeNodes;
        count = std::min(count + 1, kWakeNodes);
    }
    steps = steps + 1u;
}

void LagrangianWakeTrail::stepLeft(const std::array<double, 2>& wind, double dt) {
    if (live) {
        WakeEmitterV4 last = emitter;
        last.speedMs = 0.0;
        last.cdA = 0.0;
        last.clA = 0.0;
        step(last, wind, dt);
    }
}

TrailHit trailHit(const LagrangianWakeTrail& t, const std::array<double, 2>& p) {
    TrailHit best;
    if (!t.live || t.count == 0)
        return best;
    const WakeEmitterV4& e = t.emitter;
    if ((p[0] - e.x) * e.fwdX + (p[1] - e.z) * e.fwdZ > -kWakeMinGapM)
        return best;
    WakeParcel a{e.x, e.z, e.fwdX, e.fwdZ, e.speedMs, 0.0, kWakeRadiusM, e.cdA, e.clA};
    double along = 0.0;
    for (std::size_t k = 0; k < t.count; ++k) {
        const WakeParcel b = t.parcel(k);
        const double sx = b.x - a.x, sz = b.z - a.z;
        const double lenSq = sx * sx + sz * sz;
        const double len = std::sqrt(lenSq);
        const double u =
            lenSq > 1e-12 ? js::min(1.0, js::max(0.0, ((p[0] - a.x) * sx + (p[1] - a.z) * sz) / lenSq)) : 0.0;
        const double cx = a.x + u * sx, cz = a.z + u * sz;
        const double dx = p[0] - cx, dz = p[1] - cz;
        const double dSq = dx * dx + dz * dz;
        const double ds = along + u * len;
        const double r = a.rM + u * (b.rM - a.rM);
        const double speed = a.speedMs + u * (b.speedMs - a.speedMs);
        along += len;
        if (ds < kWakeMinGapM || speed < 10.0) {
            a = b;
            continue;
        }
        const double nearF = js::min(1.0, (ds - 1.5) / 4.5);
        const double towR = kTowRadiusM + kTowSpreadV4 * ds;
        const double towLat = exact::exp(-dSq / (2.0 * towR * towR));
        const double dfLat = exact::exp(-dSq / (2.0 * r * r));
        const double towFade = js::min(1.0, js::max(0.0, (speed - 10.0) / 10.0));
        const double speedScale = js::min(1.15, js::max(0.0, (speed - 10.0) / 50.0));
        const double towSig = js::min(1.3, js::max(0.5, a.cdA / kCdARef));
        const double dfSig = js::min(1.3, js::max(0.4, a.clA / kClARef));
        const double tow =
            nearF * exact::exp(-js::max(0.0, ds - 8.0) / kTowDecayMV4) * towLat * towFade * towSig;
        const double df =
            nearF * exact::exp(-js::max(0.0, ds - 8.0) / kDfDecayM) * dfLat * speedScale * dfSig;
        const double spray = nearF * exact::exp(-js::max(0.0, ds - 6.0) / kSprayDecayM) * dfLat *
                             js::min(1.2, js::max(0.0, (speed - 12.0) / 42.0));
        if (tow > best.tow)
            best.tow = tow;
        if (e.dirtyAir)
            best.classLoss = js::max(best.classLoss, nearF * e.dirtyAir->loss(ds) * dfLat * towFade);
        if (df > best.df) {
            best.df = df;
            best.dsM = ds;
            best.lateralM = std::sqrt(dSq);
        }
        if (spray > best.spray)
            best.spray = spray;
        a = b;
    }
    return best;
}

WakeSampleV4 sampleWakeField(std::size_t carIdx, const std::array<double, 2>& posXz,
                             const std::array<double, 2>& fwdXz, double speedMs,
                             std::span<const LagrangianWakeTrail> trails, std::size_t count, double wetness) {
    if (std::isnan(speedMs) || speedMs < 8.0)
        return {};
    double dragSq = 0.0, frontSq = 0.0, rearSq = 0.0, spraySq = 0.0, dfSq = 0.0, peak = 0.0;
    double frontCap = kFrontDfCap, rearCap = kRearDfCap;
    for (std::size_t j = 0; j < trails.size() && j < count; ++j) {
        const LagrangianWakeTrail& t = trails[j];
        if (j == carIdx || !t.live)
            continue;
        if (t.emitter.fwdX * fwdXz[0] + t.emitter.fwdZ * fwdXz[1] <= 0.0)
            continue;
        const TrailHit h = trailHit(t, posXz);
        const double drag = kTowDragCutV4 * h.tow;
        double front = kFrontDfLoss * h.df, rear = kRearDfLoss * h.df;
        if (t.emitter.dirtyAir) {
            const auto fr = DirtyAirV4::split(h.classLoss);
            front = fr[0];
            rear = fr[1];
            const auto cap = DirtyAirV4::split(t.emitter.dirtyAir->loss(kDirtyAirFromM));
            frontCap = js::max(frontCap, cap[0] * (kFrontDfCap / kFrontDfLoss));
            rearCap = js::max(rearCap, cap[1] * (kRearDfCap / kRearDfLoss));
        }
        dragSq += drag * drag;
        frontSq += front * front;
        rearSq += rear * rear;
        dfSq += h.df * h.df;
        spraySq += h.spray * h.spray;
        peak = rmax(peak, h.df);
    }
    const double wet = js::min(1.0, js::max(0.0, finiteOr(wetness, 0.0)));
    WakeSampleV4 s;
    s.dragMultiplier = 1.0 - js::min(kDragDeficitCap, std::sqrt(dragSq));
    s.frontDownforceMultiplier = 1.0 - js::min(frontCap, std::sqrt(frontSq));
    s.rearDownforceMultiplier = 1.0 - js::min(rearCap, std::sqrt(rearSq));
    s.coolingAirflowMultiplier = js::max(kCoolingFloor, 1.0 - kCoolingLoss * std::sqrt(dfSq));
    s.wakeIntensity = js::min(1.0, peak);
    s.sprayIntensity = wet > 0.0 ? js::min(1.0, std::sqrt(spraySq) * wet) : 0.0;
    return s;
}

} // namespace lcd::v4
