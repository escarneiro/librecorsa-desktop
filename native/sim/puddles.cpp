#include "sim/puddles.hpp"

#include "core/jsmath.hpp"
#include "sim/weather.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace lcd {

namespace {

/// Past the asphalt's edge, the gutter along the kerb (m)
constexpr double kGutter = 1.2;

/// A hollow holds water where the road within this many metres on either side is higher, along it and across
constexpr double kAlong = 9.0;
constexpr double kAcross = 3.0;
constexpr double kAcrossStep = 0.75;
/// It starts to hold a puddle this far under its rim (m), and is full at the second
struct Depths {
    double some;
    double full;
};
constexpr Depths kSag{0.004, 0.035};
constexpr Depths kDip{0.004, 0.03};

// The water on the road (mm) at which the first puddles come, and at which they are fullest
constexpr double kFirstPuddles = 0.35;
constexpr double kFullPuddles = 2.4;

constexpr double kNowhere = -std::numeric_limits<double>::infinity();

double heldAt(double depth, const Depths& depths) {
    const double t = js::min(1.0, js::max(0.0, (depth - depths.some) / (depths.full - depths.some)));
    return t * t * (3.0 - 2.0 * t);
}

/// As the tyres have it, from its least
double physicalShare(const TrackSample& sample, double lateral) {
    const double share = puddleShare(sample.s, lateral, sample.banking * (180.0 / std::numbers::pi),
                                     sample.slopeSin * 100.0, sample.width * 0.5);
    return js::min(1.0, js::max(0.0, share - 0.55));
}

/// How far the place is under the higher ground to its left and right
double dipAt(const TrackSample& sample, double lateral, double height) {
    double left = kNowhere;
    double right = kNowhere;
    for (double d = kAcrossStep; d <= kAcross + 1e-6; d += kAcrossStep) {
        left = js::max(left, roadHeight(sample, lateral - d));
        right = js::max(right, roadHeight(sample, lateral + d));
    }
    return js::max(0.0, js::min(left, right) - height);
}

} // namespace

double standingWater(double water) {
    if (!(water > kFirstPuddles))
        return 0.0;
    return js::min(1.0, (water - kFirstPuddles) / (kFullPuddles - kFirstPuddles));
}

Puddles findPuddles(std::span<const TrackSample> road) {
    Puddles out;
    if (road.empty())
        return out;
    out.samples.push_back(0);
    for (std::size_t i = 1; i < road.size(); i++)
        if (road[i].s - road[out.samples.back()].s >= Puddles::kStep)
            out.samples.push_back(i);

    constexpr std::size_t strips = Puddles::kStrips;
    const std::size_t count = out.samples.size();
    // In single precision, as the web keeps them
    std::vector<float> laterals(count * strips);
    std::vector<float> heights(count * strips);
    out.halfWidths.resize(count);
    for (std::size_t i = 0; i < count; i++) {
        const TrackSample& sample = road[out.samples[i]];
        const double half = sample.width * 0.5 + kGutter;
        out.halfWidths[i] = static_cast<float>(half);
        for (std::size_t j = 0; j < strips; j++) {
            const double lateral = (-1.0 + static_cast<double>(2 * j + 1) / strips) * half;
            laterals[i * strips + j] = static_cast<float>(lateral);
            heights[i * strips + j] = static_cast<float>(roadHeight(sample, lateral));
        }
    }
    const Vector3& first = road[out.samples.front()].position;
    const Vector3& last = road[out.samples.back()].position;
    out.closed = count > 2 && js::hypot(first.x - last.x, first.z - last.z) <= 8.0 * Puddles::kStep;

    constexpr auto reach = static_cast<std::size_t>(kAlong / Puddles::kStep);
    /// How far the place is under the higher road before and after it. Where an open road ends, water runs
    /// off
    const auto sagAt = [&](std::size_t i, std::size_t j, double height) {
        double behind = kNowhere;
        double ahead = kNowhere;
        for (std::size_t k = 1; k <= reach; k++) {
            if (i >= k || out.closed)
                behind = js::max(behind, heights[(i + count - k % count) % count * strips + j]);
            if (i + k < count || out.closed)
                ahead = js::max(ahead, heights[(i + k) % count * strips + j]);
        }
        return js::max(0.0, js::min(behind, ahead) - height);
    };
    out.strips.resize(count * strips);
    for (std::size_t i = 0; i < count; i++)
        for (std::size_t j = 0; j < strips; j++) {
            const TrackSample& sample = road[out.samples[i]];
            const double lateral = laterals[i * strips + j];
            const double height = heights[i * strips + j];
            const double hollow =
                js::max(heldAt(sagAt(i, j, height), kSag), heldAt(dipAt(sample, lateral, height), kDip));
            const double physical = physicalShare(sample, lateral);
            const double share = js::max(physical, hollow * (0.7 + 0.3 * physical));
            out.strips[i * strips + j] = static_cast<float>(std::isfinite(share) ? share : physical);
        }
    return out;
}

} // namespace lcd
