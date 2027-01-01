#include "v4/drive_laws.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>

namespace lcd::v4 {

// auto_gearbox.rs

namespace {

constexpr double kLiftThrottle = 0.02;
constexpr double kBraking = 0.05;
constexpr double kLimiterBandRpm = 200.0;

bool wantsUpshift(const AutoShiftInput& car, const AutoShiftSchedule& s) {
    return car.gear < car.topGear && car.engineRpm >= s.upshiftRpm && car.clutchClosed &&
           car.brake < s.upshiftMaxBrake && car.drivenGrounded &&
           (!car.drivenSpinning || car.roadRpm >= s.upshiftRpm || s.upshiftWhileSpinning);
}

std::optional<bool> downshiftWanted(const AutoShiftInput& car, const AutoShiftSchedule& s) {
    if (car.gear <= 1)
        return std::nullopt;
    if (s.brakeDownshift) {
        const BrakeDownshift& bd = *s.brakeDownshift;
        if (car.brake > bd.pedal && car.sinceDownshiftS > bd.gapS && car.lowerGearRpm < bd.rpm)
            return true;
    }
    const bool braking = car.brake > kBraking;
    const bool lugging = car.roadRpm < s.lugRpm;
    const bool offPower = braking || car.throttle < s.liftThrottle ||
                          (s.downshiftHoldS && car.sinceUpshiftS > *s.downshiftHoldS);
    if (!(lugging || (car.roadRpm < s.downshiftRpm && offPower)))
        return std::nullopt;
    if (car.lowerGearRpm >= s.upshiftRpm - s.downshiftMarginRpm)
        return std::nullopt;
    return braking || lugging;
}

} // namespace

void ManualShiftOverride::shifted(std::int8_t dir, int gear) {
    dir_ = dir;
    gear_ = gear;
    timerS_ = kManualOverrideS;
}

void ManualShiftOverride::tick(double dt) {
    timerS_ = js::max(0.0, timerS_ - dt);
}

bool ManualShiftOverride::holds(std::int8_t dir, const AutoShiftInput& car, bool needed) {
    settle(car);
    if (needed || dir_ == 0 || dir == dir_)
        return false;
    return dir < 0 || timerS_ > 0.0;
}

void ManualShiftOverride::settle(const AutoShiftInput& car) {
    if (dir_ == 0)
        return;
    const bool ended = car.gear != gear_ ||
                       (dir_ > 0 ? car.brake > kBraking || (timerS_ <= 0.0 && car.throttle < kLiftThrottle)
                                 : timerS_ <= 0.0);
    if (ended)
        clear();
}

std::int8_t autoShift(const AutoShiftInput& car, const AutoShiftSchedule& schedule,
                      ManualShiftOverride& over) {
    if (car.gear < 1)
        return 0;
    if (wantsUpshift(car, schedule))
        return over.holds(1, car, car.engineRpm >= schedule.limiterRpm - kLimiterBandRpm) ? 0 : 1;
    const std::optional<bool> needed = downshiftWanted(car, schedule);
    if (!needed)
        return 0;
    return over.holds(-1, car, *needed) ? 0 : -1;
}

// steering_torque.rs

namespace {

constexpr double kMinPatchHalfLengthM = 0.005;

double dot(const Vec3a& a, const Vec3a& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

double boostRatio(const PowerSteeringData& ps, double driverNm) {
    const double u = (driverNm - ps.deadbandNm) / js::max(1e-6, ps.rampNm);
    if (u <= 0.0)
        return 0.0;
    return u >= 1.0 ? ps.maxRatio : ps.maxRatio * u * u * (3.0 - 2.0 * u);
}

double signOrNan(double x) {
    if (std::isnan(x))
        return x;
    return x > 0.0 ? 1.0 : -1.0;
}

} // namespace

double contactHalfLengthM(double radiusM, double deflectionM) {
    const double d = js::min(js::max(0.0, deflectionM), radiusM);
    return std::sqrt(2.0 * radiusM * d - d * d);
}

double brushTrailShare(double u) {
    if (u <= 0.0)
        return 1.0;
    if (u >= 1.0)
        return 0.0;
    const double free = 1.0 - u;
    return (free * free * free) / (free + (u * u) / 3.0);
}

double rackTrailShare(double u, bool linearRackTrail) {
    const double linear = js::max(0.0, 1.0 - u);
    if (linearRackTrail)
        return linear;
    return linear * linear + u * brushTrailShare(u);
}

double spinFrictionArmM(double a, double b) {
    const double aa = js::max(kMinPatchHalfLengthM, a);
    const double bb = js::max(kMinPatchHalfLengthM, b);
    const double d = std::sqrt(aa * aa + bb * bb);
    return (2.0 * aa * bb * d + aa * aa * aa * exact::log((bb + d) / aa) +
            bb * bb * bb * exact::log((aa + d) / bb)) /
           (6.0 * aa * bb);
}

double patchTwistStiffness(double cfa, double cfk, double sigmaY, double sigmaX, double a, double b) {
    const double aa = js::max(kMinPatchHalfLengthM, a);
    const double tread = (cfa * (aa * aa + b * b)) / (3.0 * aa);
    const double carcass =
        ((cfa * aa * aa) / js::max(1e-3, sigmaY) + (cfk * b * b) / js::max(1e-3, sigmaX)) / 3.0;
    return tread > 0.0 && carcass > 0.0 ? (tread * carcass) / (tread + carcass) : 0.0;
}

double stepPatchTwist(double twistRad, double dPsiRad, double rollDistM, double a, double maxTwistRad) {
    const double t = (twistRad + dPsiRad) / (1.0 + rollDistM / js::max(kMinPatchHalfLengthM, a));
    if (t > maxTwistRad)
        return maxTwistRad;
    if (t < -maxTwistRad)
        return -maxTwistRad;
    return t;
}

double kingpinMomentNm(const Vec3a& ex, const Vec3a& ey, const Vec3a& ez, const Vec3a& n, const Vec3a& fw,
                       const Vec3a& lw, double inboardSign, double steerRad, double loadedRadiusM,
                       const KingpinGeometry& kin, const TyreLoads& loads) {
    const auto [fx, fy, fz, mz, mx] = loads;
    const double nx = dot(n, ex), ny = dot(n, ey), nz = dot(n, ez);
    const double fwx = dot(fw, ex), fwy = dot(fw, ey), fwz = dot(fw, ez);
    const double lwx = dot(lw, ex), lwy = dot(lw, ey), lwz = dot(lw, ez);
    const double fX = fx * fwx + fy * lwx + fz * nx;
    const double fY = fx * fwy + fy * lwy + fz * ny;
    const double fZ = fx * fwz + fy * lwz + fz * nz;
    double kx = inboardSign * exact::tan(kin.kpiRad);
    double ky = 1.0;
    double kz = -exact::tan(kin.casterRad);
    const double kl = std::sqrt(kx * kx + ky * ky + kz * kz);
    kx /= kl;
    ky /= kl;
    kz /= kl;
    const double r = loadedRadiusM;
    const double c0x = -inboardSign * kin.scrubRadiusM;
    const double c0y = r;
    const double c0z = -kin.casterTrailM;
    const double co = exact::cos(steerRad);
    const double si = exact::sin(steerRad);
    const double kc = kx * c0x + ky * c0y + kz * c0z;
    const double cx = c0x * co + (ky * c0z - kz * c0y) * si + kx * kc * (1.0 - co);
    const double cy = c0y * co + (kz * c0x - kx * c0z) * si + ky * kc * (1.0 - co);
    const double cz = c0z * co + (kx * c0y - ky * c0x) * si + kz * kc * (1.0 - co);
    const double ks = kx;
    const double sx = co + kx * ks * (1.0 - co);
    const double sy = kz * si + ky * ks * (1.0 - co);
    const double sz = -ky * si + kz * ks * (1.0 - co);
    const double ns = nx * sx + ny * sy + nz * sz;
    double gx = -nx + ns * sx;
    double gy = -ny + ns * sy;
    double gz = -nz + ns * sz;
    double gl = std::sqrt(gx * gx + gy * gy + gz * gz);
    if (gl == 0.0 || std::isnan(gl))
        gl = 1.0;
    gx /= gl;
    gy /= gl;
    gz /= gl;
    const double px = cx + r * gx;
    const double py = cy + r * gy;
    const double pz = cz + r * gz;
    const double mFx = py * fZ - pz * fY;
    const double mFy = pz * fX - px * fZ;
    const double mFz = px * fY - py * fX;
    return mFx * kx + mFy * ky + mFz * kz + mz * (nx * kx + ny * ky + nz * kz) +
           mx * (fwx * kx + fwy * ky + fwz * kz);
}

double driverRackTorqueNm(double rackKingpinNm, double speedMs, const PowerSteeringData* ps) {
    if (!ps)
        return rackKingpinNm;
    if (ps->maxRatio <= 0.0 || rackKingpinNm == 0.0)
        return rackKingpinNm;
    double fade = 1.0;
    if (ps->speedFadeMs) {
        const auto [v0, v1] = *ps->speedFadeMs;
        const double u = js::min(1.0, js::max(0.0, (std::fabs(speedMs) - v0) / js::max(1e-6, v1 - v0)));
        fade = 1.0 - u * u * (3.0 - 2.0 * u);
        if (fade <= 0.0)
            return rackKingpinNm;
    }
    const double column = std::fabs(rackKingpinNm) / ps->steeringRatio;
    if (column <= ps->deadbandNm)
        return rackKingpinNm;
    double lo = ps->deadbandNm;
    double hi = column;
    for (int i = 0; i < 24; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (mid * (1.0 + fade * boostRatio(*ps, mid)) > column)
            hi = mid;
        else
            lo = mid;
    }
    return signOrNan(rackKingpinNm) * 0.5 * (lo + hi) * ps->steeringRatio;
}

// wet_tyres.rs

namespace {

constexpr double kClearRefMs = 55.6;

double smoothstepJs(double a, double b, double x) {
    const double t = js::min(1.0, js::max(0.0, (x - a) / (b - a)));
    return t * t * (3.0 - 2.0 * t);
}

double treadDepth(const WetTyreTraits& traits) {
    return traits.treadDepthMm.value_or(0.0);
}

} // namespace

bool isRearFlapAllowedInWet(double wetness) {
    return !(wetness >= kRearFlapWetThreshold);
}

double wetnessFromWater(double waterMm) {
    if (!(waterMm > 0.0))
        return 0.0;
    return 1.0 - exact::exp(-waterMm / 0.4);
}

double aquaplaneFactor(const WetTyreTraits& traits, double waterMm, double speedMs, double wear) {
    if (!(waterMm > 0.0))
        return 1.0;
    const double w = js::min(1.0, js::max(0.0, finiteOr(wear, 0.0)));
    const double wearClearScale = treadDepth(traits) > 0.0 ? 1.0 - 0.55 * w : 1.0 - 0.2 * w;
    const double capacity = js::max(0.15, traits.clearMm * wearClearScale) *
                            jsPow(kClearRefMs / js::max(12.0, std::fabs(speedMs)), 0.7);
    const double excess = waterMm / capacity;
    return 1.0 - 0.8 * smoothstepJs(0.7, 1.8, excess);
}

double wetGripFactor(const WetTyreTraits& traits, double waterMm, double speedMs, double severity,
                     double wear) {
    if (!(waterMm > 0.0) || !(severity > 0.0))
        return 1.0;
    const double wet = wetnessFromWater(waterMm);
    const double film = 1.0 - (1.0 - traits.wetGrip) * wet;
    const double slickBoundaryLoss =
        treadDepth(traits) == 0.0 ? 1.0 - 0.14 * smoothstepJs(kDampMm, kWetMm, waterMm) : 1.0;
    const double deepWaterLoss = waterMm > kWetMm ? 1.0 - 0.14 * smoothstepJs(kWetMm, 2.6, waterMm) : 1.0;
    const double full =
        film * slickBoundaryLoss * deepWaterLoss * aquaplaneFactor(traits, waterMm, speedMs, wear);
    return 1.0 - (1.0 - full) * js::min(1.0, severity);
}

double wetPneumaticTrailScale(const WetTyreTraits& traits, double waterMm, double speedMs, double wear) {
    if (!(waterMm > 0.0))
        return 1.0;
    const double aqua = aquaplaneFactor(traits, waterMm, speedMs, wear);
    const double filmShift =
        1.0 - 0.12 * wetnessFromWater(waterMm) * (treadDepth(traits) == 0.0 ? 1.0 : 0.45);
    return js::max(0.25, filmShift * (0.3 + 0.7 * aqua));
}

double hydrodynamicDragN(double waterMm, double speedMs, double tyreWidthM, double fzN) {
    if (!(waterMm > 0.6) || !(speedMs > 1.0) || !(fzN > 10.0))
        return 0.0;
    const double hEffM = js::min(0.0045, (waterMm - 0.6) * 0.001);
    const double v = js::min(95.0, std::fabs(speedMs));
    const double raw = 0.5 * 1000.0 * 0.16 * js::max(0.2, tyreWidthM) * hEffM * v * v;
    return js::min(0.14 * fzN, raw);
}

double evaluateWlfGripMultiplier(const WetTyreTraits& traits, double surfaceTempC, double slipSpeedMs,
                                 double fzN, double wetness) {
    if (!(wetness > 0.0))
        return 1.0;
    const double w = wetness > 1.0 ? 1.0 : wetness;
    const double vs = slipSpeedMs > 0.0 ? slipSpeedMs : 0.0;
    const double loadRaw = (fzN > 0.0 ? fzN : 0.0) / 3800.0;
    const double loadNorm = loadRaw > 2.2 ? 2.2 : loadRaw;
    const double quench = 1.0 - 0.62 * w;
    const double flashRaw = 3.2 * loadNorm * std::sqrt(vs < 25.0 ? vs : 25.0) * quench;
    const double flashDeltaC = flashRaw > 24.0 ? 24.0 : flashRaw;
    const double tEff = surfaceTempC + 0.35 * flashDeltaC;
    const double tRef = 92.0 + traits.tempShiftC;
    const double dt = rclamp(tEff - tRef, -75.0, 80.0);
    const double logAt = (-8.86 * dt) / (101.6 + dt);
    const double logFreq = logAt + exact::log10(vs > 0.08 ? vs : 0.08);
    const double dev = logFreq + 0.35;
    const double wlfRaw = exact::exp(-0.028 * dev * dev);
    const double activeBlend = w * 0.85 > 1.0 ? 1.0 : w * 0.85;
    const double mult = 1.0 + (wlfRaw * (1.0 + 0.035 * (flashDeltaC / 12.0)) - 1.0) * activeBlend;
    return rclamp(mult, 0.84, 1.05);
}

double dynamicBristleRelaxationScale(double fzN, double fzRefN, double wetness) {
    const double w = js::min(1.0, js::max(0.0, finiteOr(wetness, 0.0)));
    if (!(w > 0.0))
        return 1.0;
    const double loadRatio = js::min(2.5, js::max(0.35, fzN / js::max(500.0, fzRefN)));
    const double footprintStretch = jsPow(loadRatio, 0.16);
    const double wetAdhesiveShortening = 1.0 - 0.14 * w;
    return js::min(1.22, js::max(0.76, footprintStretch * wetAdhesiveShortening));
}

double surfaceWetMultiplier(double wetFriction, double wetness, double severity) {
    const double w = js::min(1.0, js::max(0.0, wetness * js::min(1.0, severity)));
    return 1.0 + (wetFriction - 1.0) * w;
}

double wetWearScale(const WetTyreTraits& traits, double wetness) {
    const double w = js::min(1.0, js::max(0.0, wetness));
    return traits.dryWearScale + (traits.wetWearScale - traits.dryWearScale) * w;
}

double wetHeatScale(const WetTyreTraits& traits, double wetness) {
    const double w = js::min(1.0, js::max(0.0, wetness));
    return traits.dryHeatScale + (1.0 - traits.dryHeatScale) * w;
}

double wetRoadCoolingWK(double wetness, double speedMs) {
    const double w = js::min(1.0, js::max(0.0, wetness));
    return w * (20.0 + 1.6 * std::fabs(speedMs));
}

double wetExternalGasCoolingWK(double wetness, double speedMs) {
    const double w = js::min(1.0, js::max(0.0, wetness));
    return smoothstepJs(0.05, 0.45, w) * (2.5 + 0.18 * std::fabs(speedMs));
}

double rimWetEnvironmentCoolingWK(double wetness, double speedMs) {
    const double w = js::min(1.0, js::max(0.0, wetness));
    return smoothstepJs(0.08, 0.5, w) * (0.45 + 0.035 * std::fabs(speedMs));
}

} // namespace lcd::v4
