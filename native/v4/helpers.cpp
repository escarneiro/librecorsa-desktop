#include "v4/helpers.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <limits>
#include <vector>

namespace lcd::v4 {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

} // namespace

RimGas RimGas::merged(const std::optional<RimGasCavityThermalDataPartial>& p) const {
    RimGas r = *this;
    if (!p)
        return r;
    r.rimHeatCapacityJK = p->rimHeatCapacityJk.value_or(r.rimHeatCapacityJK);
    r.rimBrakeOverlapAreaM2 = p->rimBrakeOverlapAreaM2.value_or(r.rimBrakeOverlapAreaM2);
    r.discToRimEmissivity = p->discToRimEmissivity.value_or(r.discToRimEmissivity);
    r.discToRimConvectionWK = p->discToRimConvectionWk.value_or(r.discToRimConvectionWK);
    r.rimToAmbientConvectionWK = p->rimToAmbientConvectionWk.value_or(r.rimToAmbientConvectionWK);
    r.rimToGasConductanceWK = p->rimToGasConductanceWk.value_or(r.rimToGasConductanceWK);
    r.carcassToGasConductanceWK = p->carcassToGasConductanceWk.value_or(r.carcassToGasConductanceWK);
    r.gasHeatCapacityJK = p->gasHeatCapacityJk.value_or(r.gasHeatCapacityJK);
    r.carcassVolumeStretchPerPsi = p->carcassVolumeStretchPerPsi.value_or(r.carcassVolumeStretchPerPsi);
    return r;
}

double smoothstepAt(double x, double min, double max) {
    if (x <= min)
        return 0.0;
    if (x >= max)
        return 1.0;
    const double t = (x - min) / (max - min);
    return t * t * (3.0 - 2.0 * t);
}

std::pair<double, double> underShaftLimit(double ice, double motor, double capNm, bool motorGivesWay) {
    if (ice + motor > capNm) {
        if (motorGivesWay && motor > 0.0)
            motor = js::max(0.0, js::min(motor, capNm - js::max(0.0, ice)));
        ice = js::max(js::min(ice, 0.0), capNm - motor);
        motor = js::min(motor, capNm - ice);
    }
    return {ice, motor};
}

double rollingHeatLossAt(double tempC, double refC) {
    return clampTs(exact::exp((refC - tempC) / kRollLossFallK), kRollLossMin, 1.0);
}

double wearTemperatureFactor(double tStarC, double refC) {
    return clampTs(exact::exp(kWearPerCLn * (tStarC - refC)), kWearTempFactorMin, kWearTempFactorMax);
}

double heatHistoryGrip(double hKs, double lossPerSqrtKks) {
    return 1.0 - js::min(kHeatHistoryMaxLoss, lossPerSqrtKks * std::sqrt(js::max(0.0, hKs) / 1000.0));
}

double flatSpotThumpNm(double severity, double rotationRad, double omega, double fz,
                       std::span<const double> sectorWear) {
    if (severity <= 0.005)
        return 0.0;
    const std::size_t n = sectorWear.size();
    std::size_t flat = 0;
    for (std::size_t i = 1; i < n; ++i)
        if (sectorWear[i] > sectorWear[flat])
            flat = i;
    const double flatRad = ((static_cast<double>(flat) + 0.5) / static_cast<double>(n)) * 2.0 * kPi;
    return flatSpotVibrationNm(severity, kPi / 4.0, omega, fz, 3500.0) * exact::cos(rotationRad - flatRad);
}

TyreLayers tyreLayers(const TyresThermalPatchData& th) {
    return {th.surfaceHeatCapacity,
            th.subsurfaceHeatCapacity.value_or(0.62 * th.coreHeatCapacity),
            th.coreHeatCapacity,
            th.surfaceToSubsurfaceTransfer.value_or(2.2 * th.surfaceToCore),
            th.subsurfaceToCoreTransfer.value_or(1.4 * th.surfaceToCore),
            th.frictionHeatToSubsurface.value_or(0.22),
            th.rollingHeatToSubsurface.value_or(0.6)};
}

namespace {

/// A JS-truthy `progressiveRate`: present, not 0, not NaN
std::optional<double> progressive(const SuspensionSettingUnits& s) {
    if (s.progressiveRate && *s.progressiveRate != 0.0 && !std::isnan(*s.progressiveRate))
        return s.progressiveRate;
    return std::nullopt;
}

} // namespace

double springForce(double deflection, const SuspensionSettingUnits& s) {
    if (deflection <= 0.0)
        return 0.0;
    const double km = s.wheelRate;
    const double kh = s.helperRate;
    if (kh <= 0.0 || s.helperRange <= 0.0) {
        if (const auto p = progressive(s))
            return (km + *p * deflection) * deflection;
        return km * deflection;
    }
    const double ks = (km * kh) / (km + kh);
    const double bound = (s.helperRange * kh) / ks;
    return deflection <= bound ? ks * deflection : ks * bound + km * (deflection - bound);
}

double springDeflectionFor(double force, const SuspensionSettingUnits& s) {
    if (force <= 0.0)
        return 0.0;
    const double km = s.wheelRate;
    const double kh = s.helperRate;
    if (kh <= 0.0 || s.helperRange <= 0.0) {
        if (const auto p = progressive(s))
            return (2.0 * force) / (km + std::sqrt(km * km + 4.0 * *p * force));
        return force / km;
    }
    const double ks = (km * kh) / (km + kh);
    const double bound = (s.helperRange * kh) / ks;
    return force <= ks * bound ? force / ks : bound + (force - ks * bound) / km;
}

double damperForce(const DamperSettingsUnits& d, double v, double knee, double reboundKnee) {
    if (v >= 0.0)
        return d.slowBump * js::min(v, knee) + d.fastBump * js::max(0.0, v - knee);
    return -(d.slowRebound * js::min(-v, reboundKnee) + d.fastRebound * js::max(0.0, -v - reboundKnee));
}

double stripLoadGrip(const std::array<double, 3>& sh, double g0, double g1, double g2, double thermalRaw) {
    if (thermalRaw <= 0.0)
        return 1.0;
    const double e = kStripLoadSensitivity;
    const double sum = sh[0] * g0 * jsPow(3.0 * sh[0], e) + sh[1] * g1 * jsPow(3.0 * sh[1], e) +
                       sh[2] * g2 * jsPow(3.0 * sh[2], e);
    return sum / thermalRaw;
}

void computeBandLoadShares(std::array<double, 3>& out, double camberInRad, double pressurePsi,
                           double optimalPsi, double crownGain, double growthM, double camberShift,
                           double fyInOverFz) {
    // lc-track's patch_load.rs: `num`'s clamp, max and min are JavaScript's
    constexpr double kCamberShiftMax = 0.26;
    constexpr double kLateralShift = 0.14;
    constexpr double kShoulderShiftMax = 0.26;
    constexpr double kCentrifugalCrownPerM = 12.0;
    constexpr double kCrownMin = -0.2;
    constexpr double kCrownMax = 0.22;
    const double dCam = clampTs(camberInRad * camberShift, -kCamberShiftMax, kCamberShiftMax);
    const double latGain = kLateralShift * js::min(1.0, js::max(0.0, camberShift) / kStripCamberShift);
    const double dShoulder = clampTs(dCam - fyInOverFz * latGain, -kShoulderShiftMax, kShoulderShiftMax);
    const double pRel = optimalPsi > 0.0 ? (pressurePsi - optimalPsi) / optimalPsi : 0.0;
    const double dCrown = clampTs(crownGain * pRel + kCentrifugalCrownPerM * growthM, kCrownMin, kCrownMax);
    const double s1 = clampTs(1.0 / 3.0 + dCrown, 0.14, 0.62);
    const double s0 = clampTs((1.0 - s1) / 2.0 + dShoulder, 0.06, 0.8);
    const double s2 = js::max(0.06, 1.0 - s0 - s1);
    const double sum = s0 + s1 + s2;
    out[0] = s0 / sum;
    out[1] = s1 / sum;
    out[2] = s2 / sum;
}

double cot(double deg) {
    return 1.0 / exact::tan(js::max(5.0, deg) * kDeg2Rad);
}

double diffDialLevel(double dial) {
    return (clampTs(dial, 1.0, 12.0) - 1.0) / 11.0;
}

double rampDiffDial(double level) {
    return 0.65 + ((clampTs(level, 1.0, 12.0) - 1.0) / 11.0) * 0.7;
}

double aeroLag(double h, double tau) {
    return tau > 0.0 ? js::min(1.0, h / tau) : 1.0;
}

double bumpRubberForce(const BumpStopSettingsUnits& bs, double into, double v, double dampMax) {
    const BumpRubberDefaults d = kBumpRubberDefaults;
    const double el = bs.rate * into + bs.progression * into * into;
    const double c =
        js::min(dampMax, bs.damper.value_or(d.damper) + bs.risingDamper.value_or(d.risingDamper) * into);
    const double load = el + c * v;
    if (v >= 0.0)
        return load;
    const double etaEl = bs.reboundElasticShare.value_or(d.reboundElasticShare);
    const double etaC = bs.reboundDamperShare.value_or(d.reboundDamperShare);
    const double unload = js::max(0.0, etaEl * el + etaC * c * v);
    const double band =
        js::max(0.005, (1.5 * ((1.0 - etaEl) * el + (1.0 - etaC) * c * 0.5)) / js::max(1.0, dampMax - c));
    const double u = js::min(1.0, -v / band);
    return js::max(0.0, load + (unload - load) * u * u * (3.0 - 2.0 * u));
}

std::pair<double, double> fitMagicFormula(double falloff) {
    const auto at3 = [](double c) { return exact::sin(c * exact::atan(3.0 * exact::tan(kPi / (2.0 * c)))); };
    double lo = 1.0001;
    double hi = 1.99;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (at3(mid) > falloff)
            lo = mid;
        else
            hi = mid;
    }
    const double c = 0.5 * (lo + hi);
    return {exact::tan(kPi / (2.0 * c)), c};
}

namespace {

struct RhCell {
    std::size_t i0 = 0;
    std::size_t i1 = 0;
    double t = 0.0;
};

RhCell rhCell(const std::vector<double>& axis, double x) {
    const std::size_t n = axis.size();
    if (x <= axis[0])
        return {0, 0, 0.0};
    if (x >= axis[n - 1])
        return {n - 1, n - 1, 0.0};
    std::size_t i = 0;
    while (i < n - 2 && x > axis[i + 1])
        ++i;
    const double span = axis[i + 1] - axis[i];
    return {i, i + 1, span > 0.0 ? (x - axis[i]) / span : 0.0};
}

} // namespace

RhOut evalRhMap(const AeroRideHeightMap& map, double front, double rear) {
    const RhCell r = rhCell(map.rearRh, rear);
    const RhCell c = rhCell(map.frontRh, front);
    const auto bilinear = [&](const std::vector<std::vector<double>>& t) {
        const auto& a = t[r.i0];
        const auto& b = t[r.i1];
        const double top = a[c.i0] + (a[c.i1] - a[c.i0]) * c.t;
        const double bot = b[c.i0] + (b[c.i1] - b[c.i0]) * c.t;
        return top + (bot - top) * r.t;
    };
    return {bilinear(map.cl), bilinear(map.cd), bilinear(map.balance)};
}

bool inLapWindow(double p, double start, double end) {
    return start <= end ? p >= start && p <= end : p >= start || p <= end;
}

Slide drySlideOf(const TyresCompoundData& td) {
    const std::optional<double> treadMm = td.wetTraits ? td.wetTraits->treadDepthMm : std::nullopt;
    return Slide::dry(td.wetTraits.has_value(), treadMm, td.wetTraits ? td.wetTraits->tempShiftC : 0.0,
                      td.thermalData.surfaceHeatCapacity, td.modelData.dy0);
}

TyreRuntime createTyreRuntime(const TyresCompoundData& compound, bool rear) {
    const RearOverride* o = rear && compound.rearOverride ? &*compound.rearOverride : nullptr;
    TyresCompoundData data = compound;
    if (o) {
        data.modelData = merged(compound.modelData, o->modelData ? &*o->modelData : nullptr);
        data.camberData = merged(compound.camberData, o->camberData ? &*o->camberData : nullptr);
        data.pressureData = merged(compound.pressureData, o->pressureData ? &*o->pressureData : nullptr);
        data.thermalData = merged(compound.thermalData, o->thermalData ? &*o->thermalData : nullptr);
        data.wear = o->wear ? o->wear : compound.wear;
    }
    const TyresModelData& model = data.modelData;
    const bool ownFz0 = o && o->modelData && o->modelData->fz0.has_value();
    const double fz0 = rear && !ownFz0 ? model.fz0 * (data.rear.width / data.front.width) : model.fz0;
    const auto [b, c] = fitMagicFormula(model.falloffLevel);
    const TyresCamberData& cam = data.camberData;
    const double fla = model.frictionLimitAngle && *model.frictionLimitAngle > 0.0
                           ? *model.frictionLimitAngle
                           : kDefaultFrictionLimitAngleDeg;
    TyreRuntime t;
    t.tanPeakAngle = exact::tan(fla * kDeg2Rad);
    if (model.curve == TyreCurve::Brush)
        t.brush = createBrushTyre(model, t.tanPeakAngle, fz0);
    if (model.dyCurve)
        t.dyCurve = Lut(*model.dyCurve);
    if (t.brush) {
        t.nominalPeakBrakeSlip = brushPeakBrakeSlipRatio(t.brush->tanPeak0, t.brush->longStiffnessMult);
        t.nominalPeakDriveSlip = brushPeakDriveSlipRatio(t.brush->tanPeak0, t.brush->longStiffnessMult);
    } else {
        t.nominalPeakBrakeSlip = model.slipRatioLimit;
        t.nominalPeakDriveSlip = model.slipRatioLimit;
    }
    if (data.wear) {
        LutPoints pts;
        for (const auto& [km, pct] : data.wear->curve)
            pts.push_back({km, pct / 100.0});
        t.wearCurve = Lut(pts);
    }
    t.thermal = Lut(data.thermalData.thermalPerformanceCurve);
    if (cam.dcamberLut)
        t.camberLut = Lut(*cam.dcamberLut);
    t.pressureSpring = Lut(data.pressureData.pressureSpringCurve);
    t.pKy2 = model.pKy2;
    t.peakForceY0 = (t.dyCurve ? t.dyCurve->evaluate(fz0) : model.dy0) * fz0;
    t.peakSlipRatio = model.slipRatioLimit;
    t.b = b;
    t.c = c;
    t.useFalloff = model.useSlipFalloff;
    t.falloffLevel = model.falloffLevel;
    t.falloffSlope = js::max(0.0, model.falloffSlope);
    t.camberThrustLimit = cam.contactCamberC2 > 0.0
                              ? std::sqrt(cam.contactCamberC1 / (3.0 * cam.contactCamberC2))
                              : std::numeric_limits<double>::infinity();
    t.fz0 = fz0;
    if (model.dxCurve)
        t.dxCurve = Lut(*model.dxCurve);
    t.brakeDxMod = model.brakeDxMod.value_or(0.0);
    t.grain = tyreGrainThresholdsC(data.thermalData.optimalTempC);
    t.peakWindowC = gripCurvePeakWindowC(data.thermalData.thermalPerformanceCurve);
    t.dryOverheatSensitivity = dryOverheatSensitivityForCompound(data);
    t.thermalSize =
        rear ? (compound.rear.width * compound.rear.radius) / (compound.front.width * compound.front.radius)
             : 1.0;
    t.wearOutKm = data.wear ? data.wear->curve.back()[0] : 0.0;
    t.wearCliff = data.wear ? wearCliffShare(std::span<const std::array<double, 2>>(data.wear->curve))
                            : wearCliffShare(std::nullopt);
    t.heatHistoryLoss = data.thermalData.heatHistoryLoss.value_or(kHeatHistoryLossPerSqrtKks);
    t.v4Slide = drySlideOf(data);
    t.v4Cure = CureParams{};
    t.layers = tyreLayers(data.thermalData);
    t.rimGas = RimGas{}.merged(data.thermalData.rimGas);
    t.data = std::move(data);
    return t;
}

namespace {

double gripLossShare(const LutPoints& pts, double loss) {
    double best = 0.0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        const auto [x, g] = pts[i];
        const double floor = best * (1.0 - loss);
        if (i > 0 && g < floor) {
            const auto [x0, g0] = pts[i - 1];
            return x0 + ((g0 - floor) / js::max(1e-9, g0 - g)) * (x - x0);
        }
        best = js::max(best, g);
    }
    return 1.0;
}

double gripCliffShare(const LutPoints& pts) {
    double best = 0.0;
    double bestAt = 0.0;
    const double last = pts.back()[1];
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        const auto [x, g] = pts[i];
        if (g >= best) {
            best = g;
            bestAt = x;
            continue;
        }
        const double lost = 1.0 - g / best;
        const double left = (g - last) / best;
        const double rate = (g - pts[i + 1][1]) / best / (pts[i + 1][0] - x);
        if (lost >= kWearCliffMinLoss && left >= kWearCliffMinLoss &&
            rate >= (kWearCliffRateRatio * lost) / (x - bestAt))
            return x;
    }
    return kWearNoCliffShare;
}

} // namespace

double wearCliffShare(std::optional<std::span<const std::array<double, 2>>> curve) {
    LutPoints pts;
    if (curve && curve->size() > 1) {
        const double end = curve->back()[0];
        for (const auto& [km, pct] : *curve)
            pts.push_back({km / end, pct / 100.0});
    } else {
        for (int i = 0; i <= 100; ++i)
            pts.push_back(
                {static_cast<double>(i) / 100.0, wearGripMultiplier(static_cast<double>(i) / 100.0)});
    }
    return js::min(gripCliffShare(pts), gripLossShare(pts, kWearStopMaxLoss));
}

std::array<double, 2> gripCurvePeakWindowC(std::span<const std::array<double, 2>> curve) {
    double peak = 0.0;
    for (const auto& p : curve)
        peak = js::max(peak, p[1]);
    double first = kNaN;
    double last = kNaN;
    for (const auto& p : curve)
        if (p[1] >= peak - 1e-6) {
            first = p[0];
            break;
        }
    for (auto it = curve.rbegin(); it != curve.rend(); ++it)
        if ((*it)[1] >= peak - 1e-6) {
            last = (*it)[0];
            break;
        }
    return {first, last};
}

double tyrePeakMu(const TyreRuntime& t, double fz, TyreAxis axis) {
    const std::optional<Lut>& curve = axis == TyreAxis::Y ? t.dyCurve : t.dxCurve;
    if (curve)
        return curve->evaluate(fz);
    const TyresModelData& m = t.data.modelData;
    const double loadRef = js::max(kMinLoadRatio, fz / t.fz0);
    return axis == TyreAxis::Y ? m.dy0 * jsPow(loadRef, m.lsExpY - 1.0)
                               : m.dx0 * jsPow(loadRef, m.lsExpX - 1.0);
}

double tyreCorneringStiffnessLoadFactor(const TyreRuntime& t, double fz) {
    const double x = js::max(kMinLoadRatio, fz / t.fz0);
    const double p2 = t.pKy2 * t.pKy2;
    return (x * (p2 + 1.0)) / (p2 + x * x);
}

double tyrePeakSlipTan(const TyreRuntime& t, double fz) {
    const double fzL = js::max(fz, kMinLoadRatio * t.fz0);
    return (t.tanPeakAngle * tyrePeakMu(t, fzL, TyreAxis::Y) * fzL) /
           (t.peakForceY0 * tyreCorneringStiffnessLoadFactor(t, fzL));
}

double tyreCarcassStiffnessFactor(const TyresThermalPatchData& th, double carcassC) {
    return js::max(0.7, 1.0 + th.thermalVerticalK * (carcassC - th.thermalVerticalRefC));
}

GrainThresholds tyreGrainThresholdsC(const std::array<double, 2>& optimalTempC) {
    const auto [low, high] = optimalTempC;
    return {low - 17.0, low - 17.0, high + 5.0, high + 13.0};
}

double tyrePressureGrip(const TyresPressureData& p, double psi) {
    if (p.pressureGripLossPerPsi)
        return js::max(0.5, 1.0 / (1.0 + *p.pressureGripLossPerPsi * std::fabs(psi - p.optimalPsi)));
    const double dp = (psi - p.optimalPsi) / p.optimalPsi;
    return js::max(0.5, 1.0 - p.pressureGripSensitivity * dp * dp);
}

double tyreSlipCurve(const TyreRuntime& t, double s) {
    if (t.useFalloff && s > 1.0) {
        const double d = s - 1.0;
        return t.falloffLevel + (1.0 - t.falloffLevel) * exact::exp(-t.falloffSlope * d * d);
    }
    return exact::sin(t.c * exact::atan(t.b * s));
}

namespace {

double slipCurveOverS(const TyreRuntime& t, double s) {
    return s > 1e-6 ? tyreSlipCurve(t, s) / s : t.b * t.c;
}

} // namespace

void combinedSlipForces(const TyreRuntime& t, const TyresModelData& model, double sx, double sy,
                        CombinedSlip& out) {
    double sxm = sx;
    double sym = sy;
    if (model.newCombined) {
        sxm = sx * (1.0 - model.fxScaleSa * js::min(1.0, std::fabs(sy))) + model.fxShiftSa * sy;
        sym = sy * (1.0 - model.fyScaleSr * js::min(1.0, std::fabs(sx))) + model.fyShiftSr * sx;
    }
    const double fOverS = slipCurveOverS(t, jsHypot(sxm, sym));
    out.fx = sxm * fOverS;
    out.fy = sym * fOverS;
    out.sx = sxm;
    out.sy = sym;
}

double defaultColdPressurePsi(const TyresCompoundData& t) {
    const TyresPressureData& p = t.pressureData;
    if (p.setPsi)
        return *p.setPsi;
    const double targetGasC = 0.5 * (t.thermalData.optimalTempC[0] + t.thermalData.optimalTempC[1]);
    const double stretch = t.thermalData.rimGas && t.thermalData.rimGas->carcassVolumeStretchPerPsi
                               ? *t.thermalData.rimGas->carcassVolumeStretchPerPsi
                               : RimGas{}.carcassVolumeStretchPerPsi;
    return js::round(tyreColdPressureForGas(p.optimalPsi, p.coldRefC, targetGasC, stretch) * 10.0) / 10.0;
}

std::optional<ManagementLuts> managementLuts(const PerformanceModeData& m) {
    if (!m.energyManagement)
        return std::nullopt;
    return ManagementLuts{Lut(m.energyManagement->deployAboveSPerMj),
                          Lut(m.energyManagement->superclipBelowSPerMj)};
}

bool racesOnBlankets(const TyresPressureData& p) {
    return !p.blanketC && p.coldRefC >= 40.0;
}

double blanketTempC(const TyresCompoundData& t) {
    const TyresPressureData& p = t.pressureData;
    if (p.blanketC)
        return *p.blanketC;
    if (racesOnBlankets(p))
        return p.coldRefC;
    const auto [lo, hi] = t.thermalData.optimalTempC;
    return js::min(kTyreBlanketMaxC, 0.5 * (lo + hi));
}

double lutPeakPowerW(std::span<const std::array<double, 2>> lut) {
    const auto powerW = [](double rpm, double nm) {
        return (js::max(0.0, nm) * js::max(0.0, rpm) * kPi) / 30.0;
    };
    double best = 0.0;
    for (std::size_t i = 0; i < lut.size(); ++i) {
        const auto [r0, t0] = lut[i];
        best = js::max(best, powerW(r0, t0));
        if (i == 0)
            continue;
        const auto [rp, tp] = lut[i - 1];
        if (r0 <= rp)
            continue;
        const double b = (t0 - tp) / (r0 - rp);
        const double a = tp - b * rp;
        const double r = b < 0.0 ? -a / (2.0 * b) : kNaN;
        if (r > rp && r < r0)
            best = js::max(best, powerW(r, a + b * r));
    }
    return best;
}

namespace {

double lerpPoints(const LutPoints& t, double x) {
    if (x <= t[0][0])
        return t[0][1];
    for (std::size_t i = 1; i < t.size(); ++i)
        if (x <= t[i][0]) {
            const auto [x0, y0] = t[i - 1];
            const auto [x1, y1] = t[i];
            return x1 == x0 ? y1 : y0 + ((y1 - y0) * (x - x0)) / (x1 - x0);
        }
    return t.back()[1];
}

} // namespace

double turboSteadyBoost(const TurboData& turbo, double rpm) {
    return js::min(turbo.maxBoost,
                   turbo.maxBoost * jsPow(js::max(0.0, rpm / turbo.referenceRpm), turbo.gamma));
}

double turboBoostAsked(const TurboData& turbo, double rpm, double plate) {
    if (turbo.throttleInBoostLaw != true)
        return turboSteadyBoost(turbo, rpm) * plate;
    const double gas = turbo.gasCurve ? lerpPoints(*turbo.gasCurve, plate) : plate;
    return turbo.maxBoost * jsPow(js::min(1.0, js::max(0.0, (gas * rpm) / turbo.referenceRpm)), turbo.gamma);
}

bool suspensionSupportsHeave(SuspensionType kind) {
    return kind == SuspensionType::DoubleWishbone || kind == SuspensionType::DoubleWishboneCoilover;
}

} // namespace lcd::v4
