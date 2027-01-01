#include "v4/tread_patch.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

namespace lcd::v4 {

namespace {

bool onKerb(Surface s) {
    return s == Surface::Kerb || s == Surface::Sausage;
}

/// Across the tread, + to the left (m)
double across(std::size_t strip, double treadWidth) {
    return (static_cast<double>(strip) - 1.0) * treadWidth / 3.0;
}

} // namespace

double patchHalfLength(double radius, double deflection) {
    const double d = js::min(js::max(0.0, deflection), js::max(0.0, radius));
    const double chord = exact::sqrt(d * (2.0 * radius - d));
    const double a = std::isfinite(chord) ? chord : kShortestHalf;
    return js::min(kLongestHalf, js::max(kShortestHalf, a));
}

TreadPatch TreadPatch::forTyre(double radius, double deflection, double treadWidth) {
    return {patchHalfLength(radius, deflection), js::max(0.0, treadWidth)};
}

std::array<GroundPoint, kPlaces> TreadPatch::places(double x, double z, GroundPoint ahead) const {
    // Left of the heading, y up: up × ahead
    const GroundPoint left{ahead.z, -ahead.x};
    std::array<GroundPoint, kPlaces> out{};
    for (std::size_t strip = 0; strip < kStrips; strip++) {
        const double lat = across(strip, treadWidth);
        for (std::size_t k = 0; k < kStations.size(); k++) {
            const double lon = kStations[k] * halfLength;
            out[strip * 5 + k] = {x + ahead.x * lon + left.x * lat, z + ahead.z * lon + left.z * lat};
        }
    }
    return out;
}

bool TreadPatch::under(Ground& ground, double x, double z, double from, GroundPoint ahead,
                       PatchGround& out) const {
    const GroundPoint left{ahead.z, -ahead.x};
    if (ground.smooth()) {
        GroundHit hit;
        if (!ground.at({x, z}, from, hit))
            return false;
        const double up = js::max(1e-6, hit.normal.y);
        // The plane's own slopes along the heading and across it
        const double along = -(hit.normal.x * ahead.x + hit.normal.z * ahead.z) / up;
        const double side = -(hit.normal.x * left.x + hit.normal.z * left.z) / up;
        out = {.hit = hit,
               .slope = exact::atan(along),
               .roll = exact::atan(side),
               .strips = {},
               .kerb = onKerb(hit.surface) ? 1.0 : 0.0,
               .places = 1};
        return true;
    }
    const std::array<GroundPoint, kPlaces> at = places(x, z, ahead);
    std::array<GroundHit, kPlaces> hits;
    // A ground that can't answer them at once is asked place by place, as `atEach` does by itself
    const unsigned mask = ground.atEach(at, from, hits, kPlaces);
    if (mask == 0)
        return false;
    const auto found = [&](std::size_t i) { return (mask & (1u << i)) != 0; };

    // Weighted means in the patch's own frame, u along the heading and v to the left
    double sw = 0.0, su = 0.0, sv = 0.0, sh = 0.0, sg = 0.0;
    unsigned kerb = 0;
    unsigned hitCount = 0;
    std::array<double, kSurfaces> kindWeight{};
    std::array<std::size_t, kSurfaces> kindAt;
    kindAt.fill(std::numeric_limits<std::size_t>::max());
    std::array<double, 3> stripWeight{}, stripHeight{}, stripAlong{};
    for (std::size_t strip = 0; strip < kStrips; strip++) {
        const double v = across(strip, treadWidth);
        for (std::size_t k = 0; k < kStations.size(); k++) {
            const std::size_t i = strip * 5 + k;
            if (!found(i))
                continue;
            const GroundHit& h = hits[i];
            const double w = kStationWeights[k] / 3.0;
            const double u = kStations[k] * halfLength;
            sw += w;
            su += w * u;
            sv += w * v;
            sh += w * h.height;
            sg += w * h.grip;
            stripWeight[strip] += w;
            stripHeight[strip] += w * h.height;
            stripAlong[strip] += w * u;
            hitCount++;
            if (onKerb(h.surface))
                kerb++;
            const auto kind = static_cast<std::size_t>(h.surface);
            kindWeight[kind] += w;
            if (kindAt[kind] == std::numeric_limits<std::size_t>::max())
                kindAt[kind] = i;
        }
    }
    const double mu = su / sw, mv = sv / sw, mh = sh / sw;
    // The weighted least-squares plane h = mh + gu (u - mu) + gv (v - mv)
    double suu = 0.0, svv = 0.0, suv = 0.0, suh = 0.0, svh = 0.0;
    for (std::size_t strip = 0; strip < kStrips; strip++) {
        const double v = across(strip, treadWidth) - mv;
        for (std::size_t k = 0; k < kStations.size(); k++) {
            const std::size_t i = strip * 5 + k;
            if (!found(i))
                continue;
            const double w = kStationWeights[k] / 3.0;
            const double u = kStations[k] * halfLength - mu;
            const double dh = hits[i].height - mh;
            suu += w * u * u;
            svv += w * v * v;
            suv += w * u * v;
            suh += w * u * dh;
            svh += w * v * dh;
        }
    }
    const double det = suu * svv - suv * suv;
    const double tiny = 1e-12 * js::max(1e-12, sw);
    double gu = 0.0, gv = 0.0;
    if (det > tiny * tiny) {
        gu = (suh * svv - svh * suv) / det;
        gv = (svh * suu - suh * suv) / det;
    } else if (suu > tiny) {
        gu = suh / suu;
    } else if (svv > tiny) {
        gv = svh / svv;
    }
    gu = js::min(kSteepestPlane, js::max(-kSteepestPlane, gu));
    gv = js::min(kSteepestPlane, js::max(-kSteepestPlane, gv));
    // The plane's height under the middle
    const double height = mh - gu * mu - gv * mv;
    const double dhdx = gu * ahead.x + gv * left.x;
    const double dhdz = gu * ahead.z + gv * left.z;
    const double inv = 1.0 / exact::sqrt(dhdx * dhdx + 1.0 + dhdz * dhdz);
    // The surface with the most weight: the first kind in order on a tie
    std::size_t best = 0;
    for (std::size_t k = 1; k < kindWeight.size(); k++)
        if (kindWeight[k] > kindWeight[best])
            best = k;
    GroundHit hit = hits[kindAt[best]];
    std::array<double, 3> strips{};
    for (std::size_t s = 0; s < 3; s++)
        if (stripWeight[s] > 0.0) {
            const double v = across(s, treadWidth);
            const double u = stripAlong[s] / stripWeight[s];
            strips[s] = stripHeight[s] / stripWeight[s] - (height + gu * u + gv * v);
        }
    hit.height = height;
    hit.normal = {-dhdx * inv, inv, -dhdz * inv};
    hit.grip = sg / sw;
    out = {.hit = hit,
           .slope = exact::atan(gu),
           .roll = exact::atan(gv),
           .strips = strips,
           .kerb = static_cast<double>(kerb) / static_cast<double>(kPlaces),
           .places = hitCount};
    return true;
}

} // namespace lcd::v4
