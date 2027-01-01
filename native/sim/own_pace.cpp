#include "sim/own_pace.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>

namespace lcd {

namespace {

/// Of the limits, what the drivers plan on
constexpr double kGripUsed = 0.97;
/// Of its braking, what a car that is still racing uses at least
constexpr double kEasyBraking = 0.35;
/// About this far between the places (m)
constexpr double kStep = 2.0;

/// @param onwards the last two go on past the end
double between(const std::vector<double>& xs, const std::vector<double>& ys, double x, bool onwards) {
    const std::size_t n = xs.size();
    if (x <= xs[0])
        return ys[0];
    if (x >= xs[n - 1]) {
        if (!onwards)
            return ys[n - 1];
        const double slope = (ys[n - 1] - ys[n - 2]) / (xs[n - 1] - xs[n - 2]);
        return ys[n - 1] + slope * (x - xs[n - 1]);
    }
    std::size_t i = 1;
    while (xs[i] < x)
        i++;
    const double t = (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
    return ys[i - 1] + (ys[i] - ys[i - 1]) * t;
}

/// Each the mean of those up to `half` places away
std::vector<double> smoothed(const std::vector<double>& values, int half) {
    std::vector<double> out(values.size());
    for (std::size_t i = 0; i < values.size(); i++) {
        double sum = 0.0;
        for (int k = -half; k <= half; k++)
            sum += values[around(i, k, values.size())];
        out[i] = sum / (2 * half + 1);
    }
    return out;
}

/// How the road itself turns, from the way it points (1/m, positive to the right)
std::vector<double> bendsOf(const std::vector<GroundPoint>& at, const std::vector<GroundPoint>& right,
                            double step) {
    const std::size_t n = at.size();
    std::vector<GroundPoint> along(n);
    std::vector<double> heading(n);
    for (std::size_t i = 0; i < n; i++) {
        const GroundPoint& a = at[around(i, -2, n)];
        const GroundPoint& b = at[around(i, 2, n)];
        const double x = b.x - a.x;
        const double z = b.z - a.z;
        const double size = js::hypot(x, z);
        along[i] = {x / (size == 0.0 ? 1.0 : size), z / (size == 0.0 ? 1.0 : size)};
        heading[i] = js::atan2(x, z);
    }
    std::vector<double> bends(n);
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t a = around(i, -3, n);
        const std::size_t b = around(i, 3, n);
        const double turned = heading[b] - heading[a];
        const double least = js::atan2(js::sin(turned), js::cos(turned));
        const double towards = js::sign(along[b].x * right[i].x + along[b].z * right[i].z -
                                        (along[a].x * right[i].x + along[a].z * right[i].z));
        bends[i] = (std::abs(least) / (6.0 * step)) * (towards == 0.0 || std::isnan(towards) ? 1.0 : towards);
    }
    return smoothed(bends, 2);
}

/// The grip left along the road, of all there is, when a corner takes some
double shareAlong(double used, double most) {
    const double r = js::min(1.0, std::abs(used) / js::max(1e-6, most));
    return js::pow(js::max(0.0, 1.0 - js::pow(r, 2.0)), 0.5);
}

} // namespace

const MeasuredLimits& unmeasuredLimits() {
    static const MeasuredLimits made{{15, 25, 35, 45, 55, 65, 75, 85},
                                     {1.817, 2.101, 2.41, 2.878, 3.447, 4.1, 4.831, 5.355},
                                     {2.002, 2.237, 2.499, 2.856, 3.279, 3.652, 3.818, 3.933},
                                     {1.252, 1.327, 1.228, 1.009, 0.761, 0.506, 0.305, 0.015}};
    return made;
}

PlannedLimits::PlannedLimits(const MeasuredLimits& measured, double grip)
    : m_(measured), grip_(grip),
      // Less grip costs the slower gears some of their pull; more gives them none
      pull_(grip < 1.0 ? js::pow(js::max(0.25, grip), 0.75) : 1.0), fastest_(measured.speeds.front()) {
    while (fastest_ < 120.0 && traction(fastest_) > 0.05)
        fastest_ += 0.5;
}

double PlannedLimits::held(const std::vector<double>& limit, double v, double pressing) const {
    const double more = pressing - kGravity;
    return js::max(0.5, between(m_.speeds, limit, v, false) * kGravity +
                            limit.front() * (more > 0.0 ? more * m_.pressedShare : more)) *
           grip_;
}

double PlannedLimits::cornering(double v, double pressing) const {
    return held(m_.cornering, v, pressing);
}

double PlannedLimits::braking(double v, double pressing) const {
    return held(m_.braking, v, pressing);
}

double PlannedLimits::braking(double v) const {
    return braking(v, kGravity);
}

double PlannedLimits::traction(double v) const {
    return js::max(0.0, between(m_.speeds, m_.accelerating, v, true) * kGravity) * pull_;
}

DrivePlan planDrive(const Track& track, RacingLine line, const PlannedLimits& limits) {
    DrivePlan plan;
    double& step_ = plan.step;
    const std::size_t n = static_cast<std::size_t>(js::max(16.0, js::round(track.length() / kStep)));
    step_ = track.length() / static_cast<double>(n);

    // The line, and the road along it
    std::vector<GroundPoint> right(n);
    std::vector<GroundPoint> at(n);
    std::vector<GroundPoint> middle(n);
    plan.offsets.resize(n);
    std::vector<double> heights(n);
    std::vector<double> banking(n);
    for (std::size_t i = 0; i < n; i++) {
        const TrackSample sample = track.sampleAt(static_cast<double>(i) * step_);
        const double size = js::hypot(sample.binormal.x, sample.binormal.z);
        right[i] = {sample.binormal.x / (size == 0.0 ? 1.0 : size),
                    sample.binormal.z / (size == 0.0 ? 1.0 : size)};
        const double offset = plan.offsets[i] = lineOffset(sample, line);
        middle[i] = {sample.position.x, sample.position.z};
        at[i] = {sample.position.x + right[i].x * offset, sample.position.z + right[i].z * offset};
        heights[i] = sample.position.y;
        banking[i] = sample.banking;
    }
    heights = smoothed(smoothed(heights, 3), 3);
    std::vector<double> slope(n);
    std::vector<double> dips(n);
    std::vector<double> steps(n);
    std::vector<double> bend(n);
    for (std::size_t i = 0; i < n; i++) {
        const auto height = [&](int by) { return heights[around(i, by, n)]; };
        slope[i] = js::atan((height(1) - height(-1)) / (2.0 * step_));
        dips[i] = (height(5) - 2.0 * height(0) + height(-5)) / (25.0 * step_ * step_);

        const GroundPoint& next = at[around(i, 1, n)];
        steps[i] = js::hypot(next.x - at[i].x, next.z - at[i].z);
        const GroundPoint& a = at[around(i, -3, n)];
        const GroundPoint& b = at[i];
        const GroundPoint& c = at[around(i, 3, n)];
        const double cross = (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
        const double sides = js::hypot(b.x - a.x, b.z - a.z) * js::hypot(c.x - b.x, c.z - b.z) *
                             js::hypot(c.x - a.x, c.z - a.z);
        const double sharpness = (2.0 * std::abs(cross)) / js::max(1e-6, sides);
        const double toRight =
            (0.5 * (a.x + c.x) - b.x) * right[i].x + (0.5 * (a.z + c.z) - b.z) * right[i].z;
        bend[i] = toRight >= 0.0 ? sharpness : -sharpness;
    }
    dips = smoothed(dips, 3);
    bend = smoothed(bend, 1);
    plan.roadBends = bendsOf(middle, right, step_);
    plan.drift.resize(n);
    for (std::size_t i = 0; i < n; i++)
        plan.drift[i] = (plan.offsets[around(i, 1, n)] - plan.offsets[around(i, -1, n)]) / (2.0 * step_);

    const auto pressing = [&](std::size_t i, double v) {
        return kGravity * js::cos(slope[i]) * js::cos(banking[i]) + v * v * dips[i];
    };
    const auto cornering = [&](std::size_t i, double v) {
        return limits.cornering(v, pressing(i, v)) +
               kGravity * js::sin(banking[i]) * js::sign(bend[i] == 0.0 ? 1.0 : bend[i]);
    };
    std::vector<double>& speeds = plan.speeds;
    speeds.assign(n, limits.fastest());
    for (std::size_t i = 0; i < n; i++) {
        const double k = std::abs(bend[i]);
        if (k < 1e-5)
            continue;
        double low = 1.0;
        double high = limits.fastest();
        for (int step = 0; step < 30; step++) {
            const double v = 0.5 * (low + high);
            (v * v * k <= cornering(i, v) ? low : high) = v;
        }
        speeds[i] = low;
    }
    // Twice round the lap each time, so that its end meets its start
    const auto brake = [&] {
        for (std::size_t step = 0; step < 2 * n; step++) {
            const std::size_t i = (2 * n - 1 - step) % n;
            const std::size_t j = around(i, 1, n);
            const double v = speeds[j];
            const double slowing =
                limits.braking(v, pressing(j, v)) * shareAlong(v * v * bend[j], cornering(j, v)) +
                kGravity * js::sin(slope[i]);
            const double most = std::sqrt(v * v + 2.0 * js::max(0.5, slowing) * steps[i]);
            if (most < speeds[i])
                speeds[i] = most;
        }
    };
    const auto speedUp = [&] {
        for (std::size_t step = 0; step < 2 * n; step++) {
            const std::size_t i = step % n;
            const std::size_t j = around(i, 1, n);
            const double v = speeds[i];
            const double gaining = limits.traction(v) * shareAlong(v * v * bend[i], cornering(i, v)) -
                                   kGravity * js::sin(slope[i]);
            const double most = std::sqrt(js::max(0.0, v * v + 2.0 * gaining * steps[i]));
            if (most < speeds[j])
                speeds[j] = js::max(most, 1.0);
        }
    };
    brake();
    brake();
    for (int round = 0; round < 2; round++) {
        speedUp();
        brake();
    }
    plan.bends = std::move(bend);
    return plan;
}

OwnPace::OwnPace(const Track& track, RacingLine line, const std::optional<MeasuredLimits>& measured) {
    const PlannedLimits limits(measured ? *measured : unmeasuredLimits(), kGripUsed);
    DrivePlan plan = planDrive(track, line, limits);
    step_ = plan.step;
    speeds_ = std::move(plan.speeds);
    eased_ = speeds_;
    const std::size_t n = speeds_.size();
    for (std::size_t step = 0; step < 2 * n; step++) {
        const std::size_t i = (2 * n - 1 - step) % n;
        const double v = eased_[around(i, 1, n)];
        eased_[i] = js::min(eased_[i],
                            std::sqrt(v * v + 2.0 * kEasyBraking * limits.braking(v) * step_));
    }
}

double OwnPace::at(double s) const {
    return alongRing(std::span<const double>(speeds_), s, step_);
}

double OwnPace::eased(double s) const {
    return alongRing(std::span<const double>(eased_), s, step_);
}

double hardestBraking(const MeasuredLimits& limits, double speed) {
    return js::max(0.5, between(limits.speeds, limits.braking, speed, false) * kGravity);
}

} // namespace lcd
