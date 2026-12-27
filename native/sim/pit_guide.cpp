#include "sim/pit_guide.hpp"

#include "core/jsmath.hpp"
#include "sim/speed_plan.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace lcd {

namespace {

/// Metres of the lap over which it leaves the racing line
constexpr double kBlend = 120.0;
/// It is on the lane this far before the lane leaves the road (m)
constexpr double kJoinBefore = 15.0;
constexpr double kSpacing = 2.0;
/// Where the lane starts off the road it keeps this far inside the road's edge (m), and turns out to it over the
/// last of these (m)
constexpr double kEdgeInset = 1.0;
constexpr double kEdgeEase = 40.0;
// Points on either side that are averaged, and how many times
constexpr std::size_t kForkRadius = 6;
constexpr int kForkPasses = 3;
constexpr std::size_t kLaneRadius = 2;
constexpr int kLanePasses = 2;
/// The stored lane had a point where its resampled one turns by more (sine)
constexpr double kCorner = 0.005;
/// A car turns into its box over so much of the lane (m), more for a box further from the lane
constexpr double kIntoBox = 22.0;
constexpr double kIntoBoxPerOffset = 2.4;

double eased(double t) {
    const double u = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
    return u * u * (3.0 - 2.0 * u);
}

/// Within half a lap either way, to the last bit as the web's
double halfLap(double d, double lap) {
    const double w = std::fmod(std::fmod(d, lap) + lap, lap);
    return w > lap / 2 ? w - lap : w;
}

double orOne(double value) {
    return value != 0.0 ? value : 1.0;
}

double intoBoxRun(const PitBox& box) {
    return js::max(kIntoBox, std::abs(box.offset) * kIntoBoxPerOffset);
}

/// Right of the lane's centreline on the way into the box (m)
double intoBoxOffset(const PitBox& box, double laneM) {
    const double run = intoBoxRun(box);
    return laneM >= box.laneM - run ? box.offset * eased((laneM - (box.laneM - run)) / run) : 0.0;
}

/// A curve through the points that the lane was stored with, by lane metre: without corners
class SmoothLane {
public:
    explicit SmoothLane(const PitLane& lane) : lane_(lane) {
        const std::size_t n = lane.px.size();
        at_.push_back(0);
        for (std::size_t i = 1; i + 1 < n; i++) {
            const double ax = lane.px[i] - lane.px[i - 1];
            const double az = lane.pz[i] - lane.pz[i - 1];
            const double bx = lane.px[i + 1] - lane.px[i];
            const double bz = lane.pz[i + 1] - lane.pz[i];
            const double la = js::hypot(ax, az);
            const double lb = js::hypot(bx, bz);
            if (la > 1e-6 && lb > 1e-6 && std::abs(ax * bz - az * bx) / (la * lb) > kCorner)
                at_.push_back(i);
        }
        at_.push_back(n - 1);
        for (std::size_t j = 0; j < at_.size(); j++) {
            const std::size_t a = at_[j > 0 ? j - 1 : 0];
            const std::size_t b = at_[std::min(at_.size() - 1, j + 1)];
            const double d = orOne(lane.cum[b] - lane.cum[a]);
            tx_.push_back((lane.px[b] - lane.px[a]) / d);
            tz_.push_back((lane.pz[b] - lane.pz[a]) / d);
        }
    }

    PitLanePoint operator()(double laneM) const {
        const double m = js::max(0.0, js::min(lane_.length, laneM));
        std::size_t lo = 0;
        std::size_t hi = at_.size() - 1;
        while (hi - lo > 1) {
            const std::size_t mid = (lo + hi) >> 1;
            (lane_.cum[at_[mid]] <= m ? lo : hi) = mid;
        }
        const std::size_t i0 = at_[lo];
        const std::size_t i1 = at_[hi];
        const double h = orOne(lane_.cum[i1] - lane_.cum[i0]);
        const double t = js::max(0.0, js::min(1.0, (m - lane_.cum[i0]) / h));
        const double t2 = t * t;
        const double t3 = t2 * t;
        // Hermite's, and their slopes
        const double h00 = 2 * t3 - 3 * t2 + 1;
        const double h10 = t3 - 2 * t2 + t;
        const double h01 = -2 * t3 + 3 * t2;
        const double h11 = t3 - t2;
        const double d00 = 6 * t2 - 6 * t;
        const double d10 = 3 * t2 - 4 * t + 1;
        const double d01 = -6 * t2 + 6 * t;
        const double d11 = 3 * t2 - 2 * t;
        const auto mix = [&](double a, double b, double c, double d, const std::vector<double>& p,
                             const std::vector<double>& slope) {
            return a * p[i0] + b * h * slope[lo] + c * p[i1] + d * h * slope[hi];
        };
        PitLanePoint out;
        out.x = mix(h00, h10, h01, h11, lane_.px, tx_);
        out.z = mix(h00, h10, h01, h11, lane_.pz, tz_);
        const double dx = mix(d00, d10, d01, d11, lane_.px, tx_);
        const double dz = mix(d00, d10, d01, d11, lane_.pz, tz_);
        const double size = orOne(js::hypot(dx, dz));
        out.tx = dx / size;
        out.tz = dz / size;
        out.y = lane_.pointAt(m).y;
        return out;
    }

private:
    const PitLane& lane_;
    std::vector<std::size_t> at_;
    std::vector<double> tx_, tz_;
};

/// Each value but the first and last becomes the mean of those around it, nearer the ends of fewer
void smooth(std::span<double> values, std::size_t radius, int passes) {
    if (values.size() < 5)
        return;
    const std::size_t last = values.size() - 1;
    for (int pass = 0; pass < passes; pass++) {
        const std::vector<double> before(values.begin(), values.end());
        for (std::size_t i = 1; i < last; i++) {
            const std::size_t r = std::min({radius, i, last - i});
            double sum = 0.0;
            for (std::size_t k = i - r; k <= i + r; k++)
                sum += before[k];
            values[i] = sum / static_cast<double>(2 * r + 1);
        }
    }
}

} // namespace

PitGuide pitGuide(const Track& track, const PitLane& lane, const PitBox& box, RacingLine line) {
    PitGuide out;
    const SmoothLane curve(lane);

    // The fork, by places on the lap relative to the join
    const double joinM = js::max(0.0, js::min(lane.leaveM - kJoinBefore, box.laneM - intoBoxRun(box) - kSpacing));
    const double joinS = lane.trackSAt(joinM);
    const auto relative = [&](double laneM) { return halfLap(lane.trackSAt(laneM) - joinS, track.length()); };
    const double laneStart = js::min(0.0, relative(0.0));
    const PitLanePoint first = curve(0.0);
    const double startLateral = track.project(first.x, first.z, joinS + laneStart).lateral;
    const auto laneMAt = [&](double rel) {
        double lo = 0.0;
        double hi = joinM;
        for (int k = 0; k < 40 && hi - lo > 0.05; k++) {
            const double mid = (lo + hi) / 2;
            (relative(mid) < rel ? lo : hi) = mid;
        }
        return (lo + hi) / 2;
    };
    const auto steps = static_cast<std::size_t>(kBlend / kSpacing);
    const auto relAt = [&](std::size_t k) {
        return -kBlend + (static_cast<double>(k) * kBlend) / static_cast<double>(steps);
    };
    // How far right of the lap's centreline it eases to: the lane where that is on the road, else its side of the
    // road. Smoothed along the lap, so that none of the lap's corners is cut
    std::vector<double> target(steps + 1);
    for (std::size_t k = 0; k <= steps; k++) {
        const double rel = relAt(k);
        const double s = joinS + rel;
        if (rel >= laneStart) {
            const PitLanePoint at = curve(k == steps ? joinM : laneMAt(rel));
            target[k] = track.project(at.x, at.z, s).lateral;
        } else {
            const double edge = js::max(0.0, track.sampleAt(s).width / 2 - kEdgeInset);
            const double inside = js::max(-edge, js::min(edge, startLateral));
            target[k] = inside + (startLateral - inside) * eased(1 - (laneStart - rel) / kEdgeEase);
        }
    }
    smooth(target, kForkRadius, kForkPasses);
    for (std::size_t k = 0; k < steps; k++) {
        const double rel = relAt(k);
        const TrackSample at = track.sampleAt(joinS + rel);
        const double from = lineOffset(at, line);
        const double lateral = from + (target[k] - from) * eased((rel + kBlend) / kBlend);
        out.points.push_back(at.position + at.binormal * lateral);
    }

    // Down the lane, and into the box
    out.join = out.points.size();
    const double intoFrom = box.laneM - intoBoxRun(box);
    const double laneSteps = js::max(1.0, std::ceil((box.laneM - joinM) / kSpacing));
    bool turning = false;
    for (double k = 0; k <= laneSteps; k++) {
        const double m = joinM + ((box.laneM - joinM) * k) / laneSteps;
        if (!turning && m >= intoFrom) {
            turning = true;
            out.intoBox = out.points.size();
        }
        const double right = intoBoxOffset(box, m);
        const PitLanePoint at = curve(m);
        out.points.push_back({at.x - at.tz * right, at.y, at.z + at.tx * right});
    }
    if (!turning)
        out.intoBox = out.points.size() - 1;
    out.points.back() = {box.x, box.y, box.z};
    // The jogs in the lane's data
    std::vector<double> xs, zs;
    for (std::size_t i = out.join; i < out.points.size(); i++) {
        xs.push_back(out.points[i].x);
        zs.push_back(out.points[i].z);
    }
    smooth(xs, kLaneRadius, kLanePasses);
    smooth(zs, kLaneRadius, kLanePasses);
    for (std::size_t i = 0; i < xs.size(); i++) {
        out.points[out.join + i].x = xs[i];
        out.points[out.join + i].z = zs[i];
    }
    return out;
}

} // namespace lcd
