#include "v4/enveloping.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

namespace lcd::v4 {

namespace {
bool isKerb(Surface s) {
    return s == Surface::Kerb || s == Surface::Sausage;
}
double latOf(std::size_t strip, double treadWidth) {
    return (static_cast<double>(strip) - 1.0) * treadWidth / 3.0;
}
constexpr double kSurfaceDragFullSpeedMs = 20.0;
constexpr double kSurfaceDragSkimFromMs = 22.0;
constexpr double kSurfaceDragSkimFullMs = 50.0;
constexpr double kSurfaceDragSkimShare = 0.45;
} // namespace

double patchHalfLengthM(double radius, double deflection) {
    const double d = js::min(js::max(0.0, deflection), js::max(0.0, radius));
    const double chord = std::sqrt(d * (2.0 * radius - d));
    const double a = std::isfinite(chord) ? chord : kPatchHalfLengthMinM;
    return js::min(kPatchHalfLengthMaxM, js::max(kPatchHalfLengthMinM, a));
}

EnvelopingPatch EnvelopingPatch::forTyre(double radius, double deflection, double treadWidth) {
    return EnvelopingPatch{patchHalfLengthM(radius, deflection), js::max(0.0, treadWidth)};
}

bool EnvelopingPatch::envelope(Ground& ground, double x, double z, double probeY, double fwdX, double fwdZ,
                               EnvelopedContact& out) const {
    const double leftX = fwdZ;
    const double leftZ = -fwdX;
    if (ground.smooth()) {
        GroundHit hit;
        if (!ground.at({x, z}, probeY, hit)) {
            return false;
        }
        const double ny = js::max(1e-6, hit.normal.y);
        const double along = -(hit.normal.x * fwdX + hit.normal.z * fwdZ) / ny;
        const double across = -(hit.normal.x * leftX + hit.normal.z * leftZ) / ny;
        out = EnvelopedContact{
            hit, exact::atan(along), exact::atan(across), {}, isKerb(hit.surface) ? 1.0 : 0.0, 1};
        return true;
    }
    std::array<GroundPoint, kEnvelopeSamples> places{};
    for (std::size_t strip = 0; strip < kEnvelopeStrips; ++strip) {
        const double lat = latOf(strip, treadWidth);
        for (std::size_t k = 0; k < kEnvelopeStations.size(); ++k) {
            const double lon = kEnvelopeStations[k] * halfLength;
            places[strip * 5 + k] = GroundPoint{x + fwdX * lon + leftX * lat, z + fwdZ * lon + leftZ * lat};
        }
    }
    std::array<GroundHit, kEnvelopeSamples> hits{};
    unsigned mask = 0;
    if (ground.atOnce()) {
        mask = ground.atEach(places, probeY, hits, kEnvelopeSamples);
    } else {
        for (std::size_t i = 0; i < kEnvelopeSamples; ++i) {
            if (ground.at(places[i], probeY, hits[i])) {
                mask |= 1U << i;
            }
        }
    }
    if (mask == 0) {
        return false;
    }
    double sw = 0.0;
    double su = 0.0;
    double sv = 0.0;
    double sh = 0.0;
    double sg = 0.0;
    unsigned kerb = 0;
    unsigned nHit = 0;
    std::array<double, kSurfaces> kindW{};
    std::array<std::size_t, kSurfaces> kindAt{};
    kindAt.fill(std::numeric_limits<std::size_t>::max());
    std::array<double, 3> stripW{};
    std::array<double, 3> stripH{};
    std::array<double, 3> stripU{};
    for (std::size_t strip = 0; strip < kEnvelopeStrips; ++strip) {
        const double v = latOf(strip, treadWidth);
        for (std::size_t k = 0; k < kEnvelopeStations.size(); ++k) {
            const std::size_t i = strip * 5 + k;
            if ((mask & (1U << i)) == 0) {
                continue;
            }
            const GroundHit& h = hits[i];
            const double wgt = kEnvelopeStationWeights[k] / 3.0;
            const double u = kEnvelopeStations[k] * halfLength;
            sw += wgt;
            su += wgt * u;
            sv += wgt * v;
            sh += wgt * h.height;
            sg += wgt * h.grip;
            stripW[strip] += wgt;
            stripH[strip] += wgt * h.height;
            stripU[strip] += wgt * u;
            nHit += 1;
            if (isKerb(h.surface)) {
                kerb += 1;
            }
            const auto kind = static_cast<std::size_t>(h.surface);
            kindW[kind] += wgt;
            if (kindAt[kind] == std::numeric_limits<std::size_t>::max()) {
                kindAt[kind] = i;
            }
        }
    }
    const double mu = su / sw;
    const double mv = sv / sw;
    const double mh = sh / sw;
    double suu = 0.0;
    double svv = 0.0;
    double suv = 0.0;
    double suh = 0.0;
    double svh = 0.0;
    for (std::size_t strip = 0; strip < kEnvelopeStrips; ++strip) {
        const double v = latOf(strip, treadWidth) - mv;
        for (std::size_t k = 0; k < kEnvelopeStations.size(); ++k) {
            const std::size_t i = strip * 5 + k;
            if ((mask & (1U << i)) == 0) {
                continue;
            }
            const double wgt = kEnvelopeStationWeights[k] / 3.0;
            const double u = kEnvelopeStations[k] * halfLength - mu;
            const double dh = hits[i].height - mh;
            suu += wgt * u * u;
            svv += wgt * v * v;
            suv += wgt * u * v;
            suh += wgt * u * dh;
            svh += wgt * v * dh;
        }
    }
    const double det = suu * svv - suv * suv;
    const double tiny = 1e-12 * js::max(1e-12, sw);
    double gu = 0.0;
    double gv = 0.0;
    if (det > tiny * tiny) {
        gu = (suh * svv - svh * suv) / det;
        gv = (svh * suu - suh * suv) / det;
    } else if (suu > tiny) {
        gu = suh / suu;
    } else if (svv > tiny) {
        gv = svh / svv;
    }
    gu = js::min(kEnvelopeMaxSlope, js::max(-kEnvelopeMaxSlope, gu));
    gv = js::min(kEnvelopeMaxSlope, js::max(-kEnvelopeMaxSlope, gv));
    const double zEff = mh - gu * mu - gv * mv;
    const double dhdx = gu * fwdX + gv * leftX;
    const double dhdz = gu * fwdZ + gv * leftZ;
    const double inv = 1.0 / std::sqrt(dhdx * dhdx + 1.0 + dhdz * dhdz);
    std::size_t best = 0;
    for (std::size_t k = 1; k < kindW.size(); ++k) {
        if (kindW[k] > kindW[best]) {
            best = k;
        }
    }
    GroundHit rep = hits[kindAt[best]];
    std::array<double, 3> stripDz{};
    for (std::size_t s = 0; s < 3; ++s) {
        if (stripW[s] > 0.0) {
            const double v = latOf(s, treadWidth);
            const double u = stripU[s] / stripW[s];
            stripDz[s] = stripH[s] / stripW[s] - (zEff + gu * u + gv * v);
        }
    }
    rep.height = zEff;
    rep.normal.x = -dhdx * inv;
    rep.normal.y = inv;
    rep.normal.z = -dhdz * inv;
    rep.grip = sg / sw;
    out = EnvelopedContact{rep,
                           exact::atan(gu),
                           exact::atan(gv),
                           stripDz,
                           static_cast<double>(kerb) / static_cast<double>(kEnvelopeSamples),
                           nHit};
    return true;
}

double surfaceDragN(double rollingResistance, double fzN, double patchSpeedMs) {
    if (!(rollingResistance > 0.0) || !(fzN > 0.0) || !(patchSpeedMs > 0.0)) {
        return 0.0;
    }
    const double x = js::min(1.0, patchSpeedMs / kSurfaceDragFullSpeedMs);
    const double k = js::min(1.0, js::max(0.0, (patchSpeedMs - kSurfaceDragSkimFromMs) /
                                                   (kSurfaceDragSkimFullMs - kSurfaceDragSkimFromMs)));
    const double skim = 1.0 - (1.0 - kSurfaceDragSkimShare) * k * k * (3.0 - 2.0 * k);
    return rollingResistance * fzN * x * x * (3.0 - 2.0 * x) * skim;
}

} // namespace lcd::v4
