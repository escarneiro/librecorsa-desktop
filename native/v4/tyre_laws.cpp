#include "v4/tyre_laws.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>

namespace lcd::v4 {

namespace {} // namespace

// tyre_pressure.rs

double tyreGaugePressureAtTemperature(double psi, double fromC, double toC) {
    return ((psi + kAtmosphericPressurePsi) * (toC + kKelvin)) / (fromC + kKelvin) - kAtmosphericPressurePsi;
}

double tyreGaugePressureOfGas(double coldPsi, double fromTempC, double gasC, double stretchPerPsi) {
    const double cold = coldPsi + kAtmosphericPressurePsi;
    const double raw = (cold * (gasC + kKelvin)) / (fromTempC + kKelvin);
    const double abs = stretchPerPsi > 0.0 ? raw / (1.0 + stretchPerPsi * js::max(0.0, raw - cold)) : raw;
    return abs - kAtmosphericPressurePsi;
}

double tyreColdPressureForGas(double hotPsi, double coldTempC, double gasC, double stretchPerPsi) {
    const double r = (gasC + kKelvin) / (coldTempC + kKelvin);
    const double a = hotPsi + kAtmosphericPressurePsi;
    const double denom = r - (r > 1.0 ? a * stretchPerPsi * (r - 1.0) : 0.0);
    return a / denom - kAtmosphericPressurePsi;
}

// brush_tyre.rs

namespace {

constexpr double kPeakSlipGripShare = 0.75;
constexpr double kMinPeakSlipShare = 0.25;
constexpr double kRelaxationSmallSlipFactor = 2.0;
constexpr double kRelaxationLoadGain = 0.3;
constexpr double kRelaxationLoadRefN = 2000.0;
constexpr double kMinRollingShare = 1e-3;
constexpr double kPostPeakFalloffScale = 0.6;
constexpr double kMinPostPeakSpeedSensitivity = 0.0025;

double brushPostPeak(const BrushTyre& t, double u) {
    if (t.falloffSpeed <= 0.0)
        return 1.0;
    const double excess = u - 1.0;
    return t.falloffLevel +
           (1.0 - t.falloffLevel) / (1.0 + kPostPeakFalloffScale * t.falloffSpeed * excess * excess);
}

double pNorm(double ax, double ay, double e) {
    return e == 2.0 ? jsHypot(ax, ay) : jsPow(jsPow(ax, e) + jsPow(ay, e), 1.0 / e);
}

} // namespace

BrushTyre createBrushTyre(const TyresModelData& model, double tanPeakAngle, double fz0) {
    const double peakAngle = exact::atan(tanPeakAngle);
    const double gain = model.peakSlipLoadGain.value_or(0.0);
    BrushTyre t;
    t.tanPeak0 = tanPeakAngle;
    t.tanPeakPerRefLoad = exact::tan((1.0 + gain) * peakAngle) - tanPeakAngle;
    t.peakLoadRefN = model.peakSlipLoadRefN.value_or(fz0);
    t.peakPressureGain = model.peakSlipPressureGain.value_or(0.0);
    t.longStiffnessMult = model.longStiffnessMult ? *model.longStiffnessMult
                                                  : tanPeakAngle / js::max(1e-3, model.slipRatioLimit);
    t.exponent = model.combinedExponent && *model.combinedExponent > 0.0 ? *model.combinedExponent : 2.0;
    t.fullness = model.curveFullness.value_or(0.0);
    t.falloffLevel = model.falloffLevel;
    t.falloffSpeed = model.useSlipFalloff ? js::max(0.0, model.falloffSlope) : 0.0;
    t.speedSensitivity = model.speedSensitivity.value_or(0.0);
    t.relaxationLength = model.relaxationLengthY;
    return t;
}

double brushPeakSlipTan(const BrushTyre& t, double fz, double grip, double pressureRatio) {
    const double loaded = t.tanPeak0 + ((fz - t.peakLoadRefN) / t.peakLoadRefN) * t.tanPeakPerRefLoad;
    const double peak = (loaded * (1.0 + kPeakSlipGripShare * (grip - 1.0))) /
                        (1.0 + t.peakPressureGain * (pressureRatio - 1.0));
    return js::max(kMinPeakSlipShare * t.tanPeak0, peak);
}

double brushCurve(const BrushTyre& t, double slip, double peak) {
    const double u = slip / peak;
    if (u <= 1.0) {
        const double free = 1.0 - u;
        return 1.0 - free * free * free + t.fullness * 3.0 * u * free * free;
    }
    return brushPostPeak(t, u);
}

double brushSlipStiffness(const BrushTyre& t, double peak) {
    return (3.0 * (1.0 + t.fullness)) / peak;
}

void brushForces(const BrushTyre& t, double kappa, double tanAlpha, double peak, BrushForces& out) {
    const double rolling = js::max(kMinRollingShare, 1.0 + kappa);
    const double sx = kappa / rolling;
    const double sy = tanAlpha / rolling;
    const double peakX = peak / t.longStiffnessMult;
    const double ux = sx / peakX;
    const double uy = sy / peak;
    const double u = pNorm(std::fabs(ux), std::fabs(uy), t.exponent);
    out.slipNorm = u;
    if (u < 1e-9) {
        out.fx = 0.0;
        out.fy = 0.0;
        return;
    }
    const double s = pNorm(std::fabs(sx), std::fabs(sy), t.exponent);
    const double dirSx = sx / s;
    const double dirSy = sy / s;
    if (u <= 1.0) {
        const double free = 1.0 - u;
        const double fAdh = (1.0 + t.fullness) * 3.0 * u * free * free;
        const double fSlide = u * u * (3.0 - 2.0 * u);
        out.fx = fAdh * (ux / u) + fSlide * dirSx;
        out.fy = fAdh * (uy / u) + fSlide * dirSy;
    } else {
        const double fPost = brushPostPeak(t, u);
        out.fx = fPost * dirSx;
        out.fy = fPost * dirSy;
    }
}

double brushRelaxationLength(const BrushTyre& t, double fz, double slipNorm) {
    const double small = kRelaxationSmallSlipFactor * t.relaxationLength *
                         (1.0 + kRelaxationLoadGain * (fz / kRelaxationLoadRefN - 1.0));
    const double k = js::min(1.0, js::max(0.0, slipNorm));
    return js::max(0.25 * t.relaxationLength, small + (t.relaxationLength - small) * k);
}

double brushSpeedGrip(const BrushTyre& t, double slideMs, double slipNorm) {
    const double base = t.speedSensitivity * slideMs;
    if (slipNorm <= 1.0 || t.speedSensitivity >= kMinPostPeakSpeedSensitivity)
        return 1.0 / (1.0 + base);
    const double excessSlideMs = slideMs * (1.0 - 1.0 / slipNorm);
    return 1.0 / (1.0 + base + (kMinPostPeakSpeedSensitivity - t.speedSensitivity) * excessSlideMs);
}

// tyre_aux.rs

double wearGripMultiplier(double wear) {
    const double w = js::min(1.0, js::max(0.0, wear));
    const double past = js::max(0.0, w - 0.5);
    return 1.0 - 0.06 * w - 0.5 * (past * past);
}

double tyreCentrifugalGrowthM(double omegaRadS) {
    return js::min(kTyreCentrifugalMaxM, kTyreCentrifugalRadiusK * std::fabs(omegaRadS));
}

double flatSpotVibrationNm(double severity, double wheelAngleRad, double omegaRadS, double fz, double fz0) {
    const double absVx = std::fabs(omegaRadS) * 0.36;
    if (severity <= 0.005 || absVx <= 2.0 || fz <= 1.0)
        return 0.0;
    return severity * (fz / js::max(500.0, fz0)) * js::min(1.0, absVx / 35.0) * 16.0 *
           exact::sin(wheelAngleRad * 2.0);
}

DirtSurface dirtSurfaceOf(std::string_view name) {
    if (name == "grass")
        return DirtSurface::Grass;
    if (name == "gravel")
        return DirtSurface::Gravel;
    if (name == "runoff")
        return DirtSurface::Runoff;
    return DirtSurface::Clean;
}

double pickupPerM(DirtSurface s) {
    switch (s) {
    case DirtSurface::Grass:
        return kDirtPickupGrassPerM;
    case DirtSurface::Gravel:
        return kDirtPickupGravelPerM;
    case DirtSurface::Runoff:
        return kDirtPickupRunoffPerM;
    case DirtSurface::Clean:
        break;
    }
    return 0.0;
}

double advanceTreadDirt(double level, DirtSurface surface, double rollSpeedMs, double dt,
                        double marbleLevel) {
    const double v = std::fabs(rollSpeedMs);
    const double lv = finiteOr(level, 0.0);
    const double metres = v * dt;
    const double pickup = pickupPerM(surface);
    if (pickup > 0.0)
        return js::min(1.0, lv + pickup * metres);
    const double target = 0.6 * js::max(0.0, js::min(1.0, finiteOr(marbleLevel, 0.0)));
    if (lv < target) {
        const double marbles = (0.02 + (v / 35.0) * 0.25) * target;
        return js::min(target, lv + marbles * dt);
    }
    return js::max(target, lv - kDirtCleanPerM * metres);
}

// tyre_flash_thermal.rs

namespace {

constexpr double kFlashPowerShare = 0.36;
constexpr double kFlashSlipOnset = 1.05;
constexpr double kFlashSlipFull = 1.55;
constexpr double kFlashCoolTauBaseS = 3.4;
constexpr double kFlashDeltaCapC = 72.0;
constexpr double kFlashWetQuench = 0.65;
constexpr double kSurfaceOverheatMarginC = 16.0;
constexpr double kBulkOverheatMarginC = 10.0;
constexpr double kWlfC1 = 8.86;
constexpr double kWlfC2 = 101.6;
constexpr double kWlfHotDecayK = 0.0102;
constexpr double kDryOverheatFloor = 0.78;

double smoothstepEdges(double edge0, double edge1, double x) {
    if (x <= edge0)
        return 0.0;
    if (x >= edge1)
        return 1.0;
    const double t = (x - edge0) / (edge1 - edge0);
    return t * t * (3.0 - 2.0 * t);
}

double weighted(const std::array<double, 3>& shares, const std::array<double, 3>& v) {
    return shares[0] * v[0] + shares[1] * v[1] + shares[2] * v[2];
}

double bandOverheatGrip(double d, double sensitivity) {
    if (!(d > 0.0))
        return 1.0;
    const double c = d > 160.0 ? 160.0 : d;
    const double logAt = (-kWlfC1 * c) / (kWlfC2 + c);
    const double g = 1.0 - sensitivity * (1.0 - exact::exp(-kWlfHotDecayK * logAt * logAt));
    return g < kDryOverheatFloor ? kDryOverheatFloor : g;
}

} // namespace

double dryOverheatSensitivityForCompound(const TyresCompoundData& td) {
    if (td.thermalData.dryOverheatSensitivity)
        return js::max(0.0, js::min(1.5, *td.thermalData.dryOverheatSensitivity));
    if (td.wetTraits && td.wetTraits->tempShiftC < -5.0)
        return 1.0;
    const double dy = td.modelData.dy0;
    const double hotWin = td.thermalData.optimalTempC[1];
    const double cSurf = td.thermalData.surfaceHeatCapacity;
    if (cSurf <= 1200.0 && dy <= 1.30)
        return 0.50;
    if (hotWin >= 100.0)
        return 1.05;
    if (dy >= 1.50 && cSurf >= 1400.0)
        return 0.95;
    return 0.65;
}

double stepBandFlashTemps(std::array<double, 3>& bandFlashC, const std::array<double, 3>& bandLoadShares,
                          double fricInW, double combinedSlip, double speedMs, double wetness,
                          double thermalSize, double dt) {
    if (!(dt > 0.0) || !std::isfinite(dt))
        return weighted(bandLoadShares, bandFlashC);
    const double slideFrac = smoothstepEdges(kFlashSlipOnset, kFlashSlipFull, finiteOr(combinedSlip, 0.0));
    const double w = wetness > 0.0 ? (wetness > 1.0 ? 1.0 : wetness) : 0.0;
    const double quench = 1.0 - kFlashWetQuench * w;
    const double qTotal =
        slideFrac > 0.0 && fricInW > 0.0 ? kFlashPowerShare * fricInW * slideFrac * quench : 0.0;
    const double cFlash = kFlashHeatCapacityJK * (thermalSize > 0.2 ? thermalSize : 1.0);
    const double v = speedMs > 0.0 ? speedMs : 0.0;
    const double tauCool = kFlashCoolTauBaseS / (1.0 + 0.012 * v + 1.8 * w);
    const double invDenom = 1.0 / (1.0 + dt / tauCool);
    const double dtOverC = dt / cFlash;
    for (std::size_t b = 0; b < 3; ++b) {
        double& f = bandFlashC[b];
        const double prev = f > 0.0 && std::isfinite(f) ? f : 0.0;
        const double headroom = prev < kFlashDeltaCapC ? 1.0 - prev / kFlashDeltaCapC : 0.0;
        const double qBand = qTotal * (bandLoadShares[b] * 3.0) * headroom;
        const double next = (prev + qBand * dtOverC) * invDenom;
        f = next > 0.0 ? (next < kFlashDeltaCapC ? next : kFlashDeltaCapC) : 0.0;
    }
    return weighted(bandLoadShares, bandFlashC);
}

double evaluateDryOverheatGrip(const std::array<double, 3>& bandTempsC,
                               const std::array<double, 3>& bandFlashC,
                               const std::array<double, 3>& bandCarcassTempsC,
                               const std::array<double, 3>& bandLoadShares, double hotWindowC,
                               double sensitivity) {
    if (!(sensitivity > 0.0))
        return 1.0;
    const double surfOnset = hotWindowC + kSurfaceOverheatMarginC;
    const double bulkOnset = hotWindowC + kBulkOverheatMarginC;
    std::array<double, 3> d{};
    for (std::size_t b = 0; b < 3; ++b) {
        const double ds = bandTempsC[b] + bandFlashC[b] - surfOnset;
        const double db = bandCarcassTempsC[b] - bulkOnset;
        d[b] = ds > db ? ds : db;
    }
    if (!(d[0] > 0.0) && !(d[1] > 0.0) && !(d[2] > 0.0))
        return 1.0;
    const std::array<double, 3> g{bandOverheatGrip(d[0], sensitivity), bandOverheatGrip(d[1], sensitivity),
                                  bandOverheatGrip(d[2], sensitivity)};
    return rclamp(weighted(bandLoadShares, g), kDryOverheatFloor, 1.0);
}

} // namespace lcd::v4
