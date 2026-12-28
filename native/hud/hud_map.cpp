#include "hud/hud_map.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

namespace lcd::hud {

namespace {

constexpr double kPi = 3.141592653589793;
// BladeOrder.tsx
constexpr double kMapPad = 60.0;
constexpr double kMapMostWidth = 300.0;
constexpr double kMapMostHeight = 236.0;
constexpr double kLocalPx = 204.0;
constexpr double kLocalRadiusM = 360.0;

} // namespace

HudMap buildHudMap(const Track& track) {
    const std::vector<TrackSample>& samples = track.samples();
    const std::size_t n = samples.size();
    const std::optional<PointToPoint>& course = track.data().pointToPoint;
    const double length = track.length();
    HudMap out;
    out.lengthM = length;
    if (n == 0)
        return out;
    // In driving order: a point-to-point course's road from before its start, a circuit's whole lap
    const std::size_t first =
        course ? static_cast<std::size_t>(std::fmod(
                     std::ceil(course->startS / length * static_cast<double>(n)), static_cast<double>(n)))
               : 0;
    std::vector<std::size_t> order;
    for (std::size_t k = 0; k < n; k++) {
        const std::size_t i = (first + k) % n;
        if (!course || !course->hasNoRoad(static_cast<double>(i) / static_cast<double>(n) * length))
            order.push_back(i);
    }
    double minX = std::numeric_limits<double>::infinity();
    double maxX = -minX;
    double minZ = minX;
    double maxZ = -minX;
    for (const std::size_t i : order) {
        minX = js::min(minX, samples[i].position.x);
        maxX = js::max(maxX, samples[i].position.x);
        minZ = js::min(minZ, samples[i].position.z);
        maxZ = js::max(maxZ, samples[i].position.z);
    }
    double span = js::max(maxX - minX, maxZ - minZ);
    // `|| 1`
    if (span == 0.0 || std::isnan(span))
        span = 1.0;
    out.points.reserve(n);
    for (const TrackSample& s : samples)
        out.points.push_back({(s.position.x - minX) / span * 1000.0, (s.position.z - minZ) / span * 1000.0});
    for (std::size_t k = 0; k < order.size(); k++) {
        const auto& [x, y] = out.points[order[k]];
        out.path += (k ? "L" : "M") + js::toFixed(x, 1) + " " + js::toFixed(y, 1);
    }
    if (!course)
        out.path += "Z";
    for (std::size_t sector = 0; sector < out.sectorPaths.size(); sector++) {
        const auto inside = [&](std::size_t k) {
            return samples[order[k]].sector == static_cast<int>(sector) + 1;
        };
        std::string& path = out.sectorPaths[sector];
        const auto add = [&](std::size_t k, bool begins) {
            const auto& [x, y] = out.points[order[k]];
            path += (begins ? "M" : "L") + js::toFixed(x, 1) + " " + js::toFixed(y, 1);
        };
        for (std::size_t k = 0; k < order.size(); k++) {
            if (!inside(k))
                continue;
            add(k, k == 0 || !inside(k - 1));
            // One of the next sector too, so that they join
            const bool last = k + 1 == order.size();
            const std::size_t next = last ? 0 : k + 1;
            if (!(last && course) && !inside(next))
                add(next, false);
        }
    }
    out.w = js::round((maxX - minX) / span * 1000.0);
    out.h = js::round((maxZ - minZ) / span * 1000.0);
    out.unitsPerM = 1000.0 / span;
    out.origin = {minX, minZ};
    return out;
}

std::string mapLine(const HudMap& map, std::span<const double> x, std::span<const double> z) {
    std::string out;
    const std::size_t n = x.size();
    if (n < 2)
        return out;
    const auto add = [&](std::size_t i) {
        out += (out.empty() ? "M" : "L") + js::toFixed((x[i] - map.origin[0]) * map.unitsPerM, 1) + " " +
               js::toFixed((z[i] - map.origin[1]) * map.unitsPerM, 1);
    };
    for (std::size_t i = 0; i < n; i += std::max<std::size_t>(1, n / 160))
        add(i);
    add(n - 1);
    return out;
}

std::array<double, 2> mapPoint(const HudMap& map, double progress) {
    const auto& points = map.points;
    const double n = static_cast<double>(points.size());
    const double f = std::fmod(std::fmod(progress, 1.0) + 1.0, 1.0) * n;
    const double i = std::floor(f);
    const auto& a = points[static_cast<std::size_t>(std::fmod(i, n))];
    const auto& b = points[static_cast<std::size_t>(std::fmod(i + 1.0, n))];
    const double u = f - i;
    return {a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u};
}

double mapHeading(const HudMap& map, double progress) {
    const double look = 40.0 / js::max(1.0, map.lengthM);
    const auto [ax, ay] = mapPoint(map, progress - look);
    const auto [bx, by] = mapPoint(map, progress + look);
    return js::atan2(by - ay, bx - ax);
}

BladeMapView bladeMap(const HudMap& map, double progress, bool local) {
    BladeMapView out;
    out.local = local;
    // The whole lap's box: as wide as the order window's text, no taller than the map's shape needs
    const double vbW = map.w + kMapPad * 2.0;
    const double vbH = map.h + kMapPad * 2.0;
    const double aspect = vbH / vbW;
    const double wPx = kMapMostWidth * aspect > kMapMostHeight ? kMapMostHeight / aspect : kMapMostWidth;
    const auto start = mapPoint(map, 0.0);
    const double a = mapHeading(map, 0.0) + kPi / 2.0;
    const double nx = js::cos(a);
    const double ny = js::sin(a);

    const auto [cx, cy] = mapPoint(map, progress);
    const double r = kLocalRadiusM * map.unitsPerM;
    const double u = local ? (2.0 * r) / kLocalPx : vbW / wPx;
    out.car = {cx, cy};
    out.radius = r;
    out.unitsPerPx = u;
    if (local) {
        const double rot = -kPi / 2.0 - mapHeading(map, progress);
        out.viewBox = {cx - r, cy - r, 2.0 * r, 2.0 * r};
        out.width = kLocalPx;
        out.height = kLocalPx;
        out.rotation = js::toFixed((rot * 180.0) / kPi, 2);
    } else {
        out.viewBox = {-kMapPad, -kMapPad, vbW, vbH};
        out.width = wPx;
        out.height = wPx * aspect;
    }
    const double sfLen = 9.0 * u;
    out.startLine = {start[0] - nx * sfLen, start[1] - ny * sfLen, start[0] + nx * sfLen,
                     start[1] + ny * sfLen};
    out.outlineWidth = 11.0 * u;
    out.roadWidth = 4.0 * u;
    out.startOutlineWidth = 7.0 * u;
    out.startWidth = 4.0 * u;
    out.ringWidth = 1.5 * u;
    out.carRadius = 12.0 * u;
    out.carEdge = 2.5 * u;
    return out;
}

std::vector<BladeDot> bladeDots(const HudMap& map, double progress, bool local,
                                std::span<const double> others) {
    std::vector<BladeDot> out;
    const auto [cx, cy] = mapPoint(map, progress);
    const double rot = local ? -kPi / 2.0 - mapHeading(map, progress) : 0.0;
    const double cos = js::cos(rot);
    const double sin = js::sin(rot);
    const double reach = kLocalRadiusM * map.unitsPerM * 0.9;
    for (const double other : others) {
        const auto [x, y] = mapPoint(map, other);
        if (!local) {
            out.push_back({{x, y}, true});
            continue;
        }
        const std::array<double, 2> at{cx + (x - cx) * cos - (y - cy) * sin,
                                       cy + (x - cx) * sin + (y - cy) * cos};
        out.push_back({at, js::hypot(at[0] - cx, at[1] - cy) <= reach});
    }
    return out;
}

double dotNumberSize(int position, bool player) {
    if (player)
        return position > 9 ? 11.5 : 13.0;
    return position > 9 ? 9.5 : 10.5;
}

} // namespace lcd::hud
