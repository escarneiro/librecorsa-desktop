#include "sim/own_pace.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

namespace lcd {

namespace {

/// Of the limits, what the drivers plan on
constexpr double kGripUsed = 0.97;
/// Of its braking, what a car that is still racing uses at least
constexpr double kEasyBraking = 0.35;
/// About this far between the places (m)
constexpr double kStep = 2.0;

const MeasuredLimits& formula1Limits() {
    static const MeasuredLimits made{{15, 25, 35, 45, 55, 65, 75, 85},
                                     {1.817, 2.101, 2.41, 2.878, 3.447, 4.1, 4.831, 5.355},
                                     {2.002, 2.237, 2.499, 2.856, 3.279, 3.652, 3.818, 3.933},
                                     {1.252, 1.327, 1.228, 1.009, 0.761, 0.506, 0.305, 0.015}};
    return made;
}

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

/// m/s², at a speed and with the road pressing the car down so much
class Limits {
public:
    explicit Limits(const MeasuredLimits& measured) : m_(measured) {
        fastest_ = m_.speeds.front();
        while (fastest_ < 120.0 && traction(fastest_) > 0.05)
            fastest_ += 0.5;
    }

    double cornering(double v, double pressing) const { return held(m_.cornering, v, pressing); }
    double braking(double v, double pressing) const { return held(m_.braking, v, pressing); }
    double traction(double v) const {
        return js::max(0.0, between(m_.speeds, m_.accelerating, v, true) * kGravity) *
               js::pow(kGripUsed, 0.75);
    }
    double fastest() const { return fastest_; }

private:
    double held(const std::vector<double>& limit, double v, double pressing) const {
        return js::max(0.5, between(m_.speeds, limit, v, false) * kGravity +
                                limit.front() * (pressing - kGravity)) *
               kGripUsed;
    }

    const MeasuredLimits& m_;
    double fastest_;
};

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

/// The grip left along the road, of all there is, when a corner takes some
double shareAlong(double used, double most) {
    const double r = js::min(1.0, std::abs(used) / js::max(1e-6, most));
    return js::pow(js::max(0.0, 1.0 - js::pow(r, 2.0)), 0.5);
}

} // namespace

OwnPace::OwnPace(const Track& track, RacingLine line, const std::optional<MeasuredLimits>& measured) {
    const Limits limits(measured ? *measured : formula1Limits());
    const std::size_t n = static_cast<std::size_t>(js::max(16.0, js::round(track.length() / kStep)));
    step_ = track.length() / static_cast<double>(n);

    // The line, and the road along it
    std::vector<GroundPoint> right(n);
    std::vector<GroundPoint> at(n);
    std::vector<double> heights(n);
    std::vector<double> banking(n);
    for (std::size_t i = 0; i < n; i++) {
        const TrackSample sample = track.sampleAt(static_cast<double>(i) * step_);
        const double size = js::hypot(sample.binormal.x, sample.binormal.z);
        right[i] = {sample.binormal.x / (size == 0.0 ? 1.0 : size),
                    sample.binormal.z / (size == 0.0 ? 1.0 : size)};
        const double offset = lineOffset(sample, line);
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

    const auto pressing = [&](std::size_t i, double v) {
        return kGravity * js::cos(slope[i]) * js::cos(banking[i]) + v * v * dips[i];
    };
    const auto cornering = [&](std::size_t i, double v) {
        return limits.cornering(v, pressing(i, v)) +
               kGravity * js::sin(banking[i]) * js::sign(bend[i] == 0.0 ? 1.0 : bend[i]);
    };
    std::vector<double>& speeds = speeds_;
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
    eased_ = speeds;
    for (std::size_t step = 0; step < 2 * n; step++) {
        const std::size_t i = (2 * n - 1 - step) % n;
        const double v = eased_[around(i, 1, n)];
        eased_[i] = js::min(eased_[i],
                            std::sqrt(v * v + 2.0 * kEasyBraking * limits.braking(v, kGravity) * step_));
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
