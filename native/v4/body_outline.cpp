#include "v4/body_outline.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace lcd::v4 {

namespace {

ContactBox boxOf(double halfLengthM, double halfWidthM, double centreAheadM) {
    return {halfLengthM, halfWidthM, centreAheadM,
            jsHypot(halfLengthM + std::fabs(centreAheadM), halfWidthM)};
}

} // namespace

ContactBox defaultContactBox() {
    return boxOf(2.5, 0.975, 0.0);
}

ContactBox contactBoxOfOutline(std::span<const OutlinePoint> points) {
    if (points.empty())
        return defaultContactBox();
    double halfWidth = 0.0;
    double front = -std::numeric_limits<double>::infinity();
    double rear = std::numeric_limits<double>::infinity();
    for (const OutlinePoint& p : points) {
        halfWidth = js::max(halfWidth, std::fabs(p.x));
        front = js::max(front, p.z);
        rear = js::min(rear, p.z);
    }
    return boxOf(0.5 * (front - rear), halfWidth, 0.5 * (front + rear));
}

std::vector<std::size_t> convexHullIndices(std::span<const OutlinePoint> pts) {
    const auto before = [&](std::size_t i, std::size_t j) {
        const double dx = pts[i].x - pts[j].x;
        const double d = dx == 0.0 || std::isnan(dx) ? pts[i].z - pts[j].z : dx;
        return d < 0.0;
    };
    std::vector<std::size_t> order(pts.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    for (std::size_t k = 1; k < order.size(); ++k) {
        std::size_t m = k;
        while (m > 0 && before(order[m], order[m - 1])) {
            std::swap(order[m], order[m - 1]);
            --m;
        }
    }
    const auto cross = [&](std::size_t o, std::size_t a, std::size_t b) {
        return (pts[a].x - pts[o].x) * (pts[b].z - pts[o].z) - (pts[a].z - pts[o].z) * (pts[b].x - pts[o].x);
    };
    const auto half = [&](auto first, auto last) {
        std::vector<std::size_t> h;
        for (auto it = first; it != last; ++it) {
            const std::size_t i = *it;
            while (h.size() >= 2 && cross(h[h.size() - 2], h[h.size() - 1], i) <= 0.0)
                h.pop_back();
            h.push_back(i);
        }
        if (!h.empty())
            h.pop_back();
        return h;
    };
    std::vector<std::size_t> out = half(order.begin(), order.end());
    const std::vector<std::size_t> upper = half(order.rbegin(), order.rend());
    out.insert(out.end(), upper.begin(), upper.end());
    return out;
}

void writeOutlineEdges(std::span<const double> corners, std::size_t k, std::span<double> out) {
    if (k == 0)
        return;
    double ax = corners[2 * k - 2];
    double az = corners[2 * k - 1];
    for (std::size_t i = 0; i < k; ++i) {
        const double bx = corners[2 * i];
        const double bz = corners[2 * i + 1];
        const double dx = bx - ax;
        const double dz = bz - az;
        double len = jsHypot(dx, dz);
        if (len == 0.0 || std::isnan(len))
            len = 1.0;
        double nx = -dz / len;
        double nz = dx / len;
        double c = nx * ax + nz * az;
        if (c < 0.0) {
            nx = -nx;
            nz = -nz;
            c = -c;
        }
        const std::size_t e = i * kOutlineEdgeStride;
        out[e] = nx;
        out[e + 1] = nz;
        out[e + 2] = c;
        ax = bx;
        az = bz;
    }
}

std::vector<OutlinePoint> bodyOutline(const CarPhysicsConfig& cfg, const TyresCompoundData& tyres,
                                      std::optional<BodyPlan> plan) {
    const ChassisData& ch = cfg.chassis;
    const double a = ch.wheelbase * (1.0 - ch.frontWeightFraction);
    const double b = ch.wheelbase * ch.frontWeightFraction;
    const double halfF = ch.trackWidthFront * 0.5 + 0.5 * tyres.front.width;
    const double halfR = ch.trackWidthRear * 0.5 + 0.5 * tyres.rear.width;
    if (plan && !plan->empty()) {
        const double mid = 0.5 * (a - b);
        std::vector<OutlinePoint> pts;
        for (const auto& [x, z] : *plan) {
            pts.push_back({x, z + mid});
            if (x > 0.0)
                pts.push_back({-x, z + mid});
        }
        for (const double side : {1.0, -1.0}) {
            pts.push_back({side * halfF, a + tyres.front.radius});
            pts.push_back({side * halfF, a - tyres.front.radius});
            pts.push_back({side * halfR, -b + tyres.rear.radius});
            pts.push_back({side * halfR, -b - tyres.rear.radius});
        }
        std::vector<OutlinePoint> hull;
        for (const std::size_t i : convexHullIndices(pts))
            hull.push_back(pts[i]);
        return hull;
    }
    double noseZ = a;
    for (const WingData& w : cfg.aero.wings)
        noseZ = js::max(noseZ, w.positionZ);
    noseZ += 0.3;
    double tailZ = -b;
    for (const WingData& w : cfg.aero.wings)
        tailZ = js::min(tailZ, w.positionZ);
    tailZ -= 0.3;
    std::vector<OutlinePoint> out;
    for (const double side : {1.0, -1.0}) {
        const std::array<std::pair<double, double>, 5> corners{
            {{halfF, noseZ}, {halfF, a}, {0.85, 0.0}, {halfR, -b}, {0.5, tailZ}}};
        for (const auto& [x, z] : corners)
            out.push_back({side * x, z});
    }
    return out;
}

ContactBox contactBoxOfBody(std::span<const OutlinePoint> outline, std::optional<BodyPlan> plan) {
    return plan && !plan->empty() ? contactBoxOfOutline(outline) : defaultContactBox();
}

std::optional<ContactBox> contactBoxOfConfig(const CarPhysicsConfig& cfg, std::optional<BodyPlan> plan) {
    std::optional<BodyPlan> body = plan;
    if (!body && cfg.chassis.bodyPlan)
        body = BodyPlan(*cfg.chassis.bodyPlan);
    const auto tyres = cfg.tyreCompounds.find(cfg.compoundSlots.soft);
    if (tyres == cfg.tyreCompounds.end())
        return std::nullopt;
    return contactBoxOfBody(bodyOutline(cfg, tyres->second, body), body);
}

void mergePlankContact(PlankContactTelemetry& into, const PlankContactTelemetry& from) {
    into.count = from.count;
    into.halfWidthM = from.halfWidthM;
    into.points = from.points;
    for (std::size_t k = 0; k < 4; ++k) {
        into.peakN[k] = js::max(into.peakN[k], from.peakN[k]);
        into.workJ[k] += from.workJ[k];
        into.contactS[k] += from.contactS[k];
        into.minClearanceM[k] = js::min(into.minClearanceM[k], from.minClearanceM[k]);
    }
    into.spanS += from.spanS;
    if (from.outline) {
        if (!into.outline)
            into.outline.emplace();
        mergePlankOutline(*into.outline, *from.outline);
    }
}

void mergePlankOutline(PlankOutlineTelemetry& into, const PlankOutlineTelemetry& from) {
    into.count = from.count;
    into.points = from.points;
    for (std::size_t k = 0; k < kPlankOutlineMax; ++k) {
        into.skid[k] = from.skid[k];
        into.contactS[k] += from.contactS[k];
        into.minClearanceM[k] = js::min(into.minClearanceM[k], from.minClearanceM[k]);
    }
}

void drainPlankContact(PlankContactTelemetry& w) {
    w.peakN = {};
    w.workJ = {};
    w.contactS = {};
    w.minClearanceM = {kPlankFarM, kPlankFarM, kPlankFarM, kPlankFarM};
    w.spanS = 0.0;
    if (w.outline) {
        w.outline->contactS = {};
        w.outline->minClearanceM.fill(kPlankFarM);
    }
}

PlankContactTelemetry copyPlankContact(const PlankContactTelemetry& w) {
    PlankContactTelemetry out;
    mergePlankContact(out, w);
    return out;
}

} // namespace lcd::v4
