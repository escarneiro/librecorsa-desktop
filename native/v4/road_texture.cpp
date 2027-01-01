#include "v4/road_texture.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

namespace lcd::v4 {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kIso8608N0 = 0.1;
constexpr double kRoadGd0 = 4e-6;
constexpr double kLongestWavelengthM = 5.0;
constexpr double kShortestWavelengthM = 0.2;
constexpr std::size_t kBands = 6;
constexpr double kSincMax = 12.0;
constexpr std::size_t kSincSteps = 1024;
constexpr std::size_t kSinSteps = std::size_t{1} << 12;
constexpr std::int32_t kSinMask = static_cast<std::int32_t>(kSinSteps - 1);
constexpr std::int32_t kCosOffset = static_cast<std::int32_t>(kSinSteps >> 2);

struct Tables {
    std::array<double, kSincSteps + 2> sinc{};
    std::array<double, kSinSteps + 1> sin{};
    double invTwoPiSteps = 0.0;
    std::array<double, kBands> bandK{};
    std::array<double, kBands> bandKx{};
    std::array<double, kBands> bandKz{};
    std::array<double, kBands> bandAmp{};
    std::array<double, kBands> bandPhase{};
    double rmsM = 0.0;
};

Tables buildTables() {
    Tables t;
    for (std::size_t i = 0; i < t.sinc.size(); ++i) {
        const double x = (static_cast<double>(i) * kSincMax) / static_cast<double>(kSincSteps);
        t.sinc[i] = x > 0.0 ? exact::sin(x) / x : 1.0;
    }
    for (std::size_t i = 0; i < t.sin.size(); ++i)
        t.sin[i] = exact::sin((static_cast<double>(i) * 2.0 * kPi) / static_cast<double>(kSinSteps));
    const double goldenAngle = kPi * (3.0 - std::sqrt(5.0));
    const double ratio =
        jsPow(kLongestWavelengthM / kShortestWavelengthM, 1.0 / (static_cast<double>(kBands) - 1.0));
    const double halfBand = std::sqrt(ratio);
    t.invTwoPiSteps = static_cast<double>(kSinSteps) / (2.0 * kPi);
    for (std::size_t i = 0; i < kBands; ++i) {
        const double fi = static_cast<double>(i);
        const double n = 1.0 / (kLongestWavelengthM / jsPow(ratio, fi));
        const double dn = n * (halfBand - 1.0 / halfBand);
        const double q = kIso8608N0 / n;
        const double gd = kRoadGd0 * (q * q);
        const double k = 2.0 * kPi * n;
        const double heading = (fi + 0.5) * goldenAngle;
        t.bandK[i] = k;
        t.bandKx[i] = k * exact::cos(heading);
        t.bandKz[i] = k * exact::sin(heading);
        t.bandAmp[i] = std::sqrt(2.0 * gd * dn);
        t.bandPhase[i] = 2.0 * kPi * std::fmod(fi * std::numbers::sqrt2, 1.0);
    }
    double s = 0.0;
    for (const double a : t.bandAmp)
        s = s + 0.5 * a * a;
    t.rmsM = std::sqrt(s);
    return t;
}

const Tables& tables() {
    static const Tables t = buildTables();
    return t;
}

double sincAt(const Tables& t, double x) {
    if (x >= kSincMax)
        return exact::sin(x) / x;
    const double u = (x * static_cast<double>(kSincSteps)) / kSincMax;
    const std::int32_t i = toInt32(u);
    const auto at = [&](std::int32_t k) {
        return k >= 0 && static_cast<std::size_t>(k) < t.sinc.size()
                   ? t.sinc[static_cast<std::size_t>(k)]
                   : std::numeric_limits<double>::quiet_NaN();
    };
    return at(i) + (at(i + 1) - at(i)) * (u - static_cast<double>(i));
}

constexpr std::array<ConcreteSlabZone, 2> kSebringZones{{
    {265.0, 205.0, 130.0, 100.0, 22.0, 2.8, 0.14, 7.62, 6.1, 0.0065, 0.0038, 0.18},
    {-425.0, 390.0, 145.0, 135.0, 24.0, 3.4, -0.18, 7.62, 6.1, 0.009, 0.0052, 0.18},
}};
const CircuitRoadProfile kSebringRoadProfile{1.5, kSebringZones};

double slabHash(double ix, double iz) {
    std::uint32_t n = static_cast<std::uint32_t>(toInt32(ix)) * 374'761'393u +
                      static_cast<std::uint32_t>(toInt32(iz)) * 668'265'263u;
    n = (n ^ (n >> 13)) * 1'274'126'177u;
    n = n ^ (n >> 16);
    return (static_cast<double>(n) / 2'147'483'647.5) - 1.0;
}

double fade5(double t) {
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

double dfade5(double t) {
    return 30.0 * t * t * (t - 1.0) * (t - 1.0);
}

struct ZoneWeight {
    double w = 0.0;
    double dx = 0.0;
    double dz = 0.0;
};

std::optional<ZoneWeight> zoneWeight(double x, double z, const ConcreteSlabZone& zf) {
    const double rx = x - zf.cx;
    const double ax = std::fabs(rx);
    if (ax >= zf.halfX)
        return std::nullopt;
    const double rz = z - zf.cz;
    const double az = std::fabs(rz);
    if (az >= zf.halfZ)
        return std::nullopt;
    const double invFade = 1.0 / js::max(1e-3, zf.fadeM);
    const double mx = zf.halfX - ax;
    const double mz = zf.halfZ - az;
    double wx = 1.0, dwx = 0.0;
    if (mx < zf.fadeM) {
        const double t = mx * invFade;
        wx = fade5(t);
        dwx = (rx >= 0.0 ? -1.0 : 1.0) * dfade5(t) * invFade;
    }
    double wz = 1.0, dwz = 0.0;
    if (mz < zf.fadeM) {
        const double t = mz * invFade;
        wz = fade5(t);
        dwz = (rz >= 0.0 ? -1.0 : 1.0) * dfade5(t) * invFade;
    }
    return ZoneWeight{wx * wz, dwx * wz, wx * dwz};
}

std::array<double, 3> evalConcreteSlabs(double worldX, double worldZ, double patchA, double seamScale,
                                        const ConcreteSlabZone& zone, bool needSlope) {
    const double ca = exact::cos(zone.gridAngleRad);
    const double sa = exact::sin(zone.gridAngleRad);
    const double lx = worldX - zone.cx;
    const double lz = worldZ - zone.cz;
    const double u = lx * ca + lz * sa;
    const double v = -lx * sa + lz * ca;
    const double invL = 1.0 / zone.slabLengthM;
    const double invW = 1.0 / zone.slabWidthM;
    const double gu = u * invL;
    const double gv = v * invW;
    const double iu = std::floor(gu);
    const double iv = std::floor(gv);
    const double fu = gu - iu;
    const double fv = gv - iv;
    const double h00 = slabHash(iu, iv);
    const double h10 = slabHash(iu + 1.0, iv);
    const double h01 = slabHash(iu, iv + 1.0);
    const double h11 = slabHash(iu + 1.0, iv + 1.0);
    const double su = fade5(fu);
    const double sv = fade5(fv);
    const double a0 = h00 + (h10 - h00) * su;
    const double a1 = h01 + (h11 - h01) * su;
    double h = zone.slabAmpM * (a0 + (a1 - a0) * sv);
    double dhu = 0.0, dhv = 0.0;
    if (needSlope) {
        const double dsu = dfade5(fu) * invL;
        const double dsv = dfade5(fv) * invW;
        dhu = zone.slabAmpM * (((h10 - h00) + ((h11 - h01) - (h10 - h00)) * sv) * dsu);
        dhv = zone.slabAmpM * ((a1 - a0) * dsv);
    }
    if (zone.seamAmpM > 0.0 && seamScale > 0.0) {
        const double sig = zone.seamSigmaM;
        const double env = 1.0 / std::sqrt(1.0 + (patchA / sig) * (patchA / sig));
        const double amp = zone.seamAmpM * env * seamScale;
        const double invTwoSig2 = 0.5 / (sig * sig);
        const double du = (fu < 0.5 ? fu : fu - 1.0) * zone.slabLengthM;
        if (std::fabs(du) < sig * 4.0) {
            const double e = exact::exp(-du * du * invTwoSig2);
            const double lip = 0.35 * (du / sig);
            h += amp * (-1.0 + lip) * e;
            if (needSlope)
                dhu += amp * (0.35 / sig - (-1.0 + lip) * (du / (sig * sig))) * e;
        }
        const double dv = (fv < 0.5 ? fv : fv - 1.0) * zone.slabWidthM;
        if (std::fabs(dv) < sig * 4.0) {
            const double e = exact::exp(-dv * dv * invTwoSig2);
            const double ampV = 0.55 * amp;
            h += -ampV * e;
            if (needSlope)
                dhv += ampV * (dv / (sig * sig)) * e;
        }
    }
    if (needSlope)
        return {h, dhu * ca - dhv * sa, dhu * sa + dhv * ca};
    return {h, 0.0, 0.0};
}

} // namespace

const CircuitRoadProfile* circuitRoadProfile(std::optional<std::string_view> trackId) {
    return trackId == "sebring" ? &kSebringRoadProfile : nullptr;
}

double roadTextureRmsM() {
    return tables().rmsM;
}

double roadTextureHeightM(double worldX, double worldZ, double patchHalfLengthM, RoadTextureSlope* slope,
                          const CircuitRoadProfile* profile, double seamScale) {
    const Tables& t = tables();
    const bool needSlope = slope != nullptr;
    double h = 0.0, dx = 0.0, dz = 0.0;
    const double patchA = patchHalfLengthM > 0.0 ? patchHalfLengthM : 0.0;
    for (std::size_t i = 0; i < kBands; ++i) {
        const double amp = t.bandAmp[i] * sincAt(t, t.bandK[i] * patchA);
        const double u = (t.bandKx[i] * worldX + t.bandKz[i] * worldZ + t.bandPhase[i]) * t.invTwoPiSteps;
        const double uf = std::floor(u);
        const double frac = u - uf;
        const std::int32_t idx = toInt32(uf) & kSinMask;
        const double s0 = t.sin[static_cast<std::size_t>(idx)];
        const double s1 = t.sin[static_cast<std::size_t>(idx) + 1];
        const double sVal = s0 + (s1 - s0) * frac;
        h += amp * sVal;
        if (needSlope) {
            const auto cIdx = static_cast<std::size_t>((idx + kCosOffset) & kSinMask);
            const double cVal = t.sin[cIdx] + (t.sin[cIdx + 1] - t.sin[cIdx]) * frac;
            const double c = amp * cVal;
            dx += c * t.bandKx[i];
            dz += c * t.bandKz[i];
        }
    }
    if (profile) {
        double roughScale = profile->baseRoughnessScale;
        double dRoughDx = 0.0, dRoughDz = 0.0;
        double slabH = 0.0, slabDx = 0.0, slabDz = 0.0;
        for (const ConcreteSlabZone& zone : profile->slabZones) {
            const auto zw = zoneWeight(worldX, worldZ, zone);
            if (!zw || zw->w <= 0.0)
                continue;
            const double extraRough = zone.roughnessScale - profile->baseRoughnessScale;
            roughScale += zw->w * extraRough;
            if (needSlope) {
                dRoughDx += zw->dx * extraRough;
                dRoughDz += zw->dz * extraRough;
            }
            const auto [sh, sDx, sDz] = evalConcreteSlabs(worldX, worldZ, patchA, seamScale, zone, needSlope);
            slabH += zw->w * sh;
            if (needSlope) {
                slabDx += zw->w * sDx + zw->dx * sh;
                slabDz += zw->w * sDz + zw->dz * sh;
            }
        }
        if (needSlope) {
            dx = dx * roughScale + h * dRoughDx + slabDx;
            dz = dz * roughScale + h * dRoughDz + slabDz;
        }
        h = h * roughScale + slabH;
    }
    if (slope) {
        slope->dhdx = dx;
        slope->dhdz = dz;
    }
    return h;
}

} // namespace lcd::v4
