#include "sim/own_line.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace lcd {

namespace {

/// Between the places that have a speed, at most (m)
constexpr double kStep = 5.0;
/// The bend is taken from points this far before and after, and crests from farther (m)
constexpr double kBendReach = 10.0;
constexpr double kCrestReach = 20.0;
/// Beyond the width of the car (m)
constexpr double kEdgeRoom = 0.4;

// Out onto the kerbs (m). Over an edge with a kerb by this much:
constexpr double kKerbAllowance = 0.6;
// From the middle of the outer wheels to where a kerb ends or gets too tall, half a tyre and a little:
constexpr double kKerbRoom = 0.3;
// The other wheels stay on the asphalt by this much
constexpr double kFarWheels = 0.25;
/// A road that ends this much inside its width ends in a lip
constexpr double kLip = 0.05;
/// Banking less than this doesn't count (rad)
constexpr double kLevel = (4.0 * std::numbers::pi) / 180.0;
/// m/s
constexpr double kFastest = 110.0;

/// Of a car's brakes, and more than that in a corner
constexpr double kBrakesUsed = 0.85;
constexpr double kCornersOverBrakes = 1.1;
/// Of the air that a car's brakes were measured in, at `AutopilotData::airSpeed` (kg/m³)
constexpr double kUsualAir = 1.06;
constexpr double kSeaLevelAir = 1.225;
/// Of measured limits
constexpr double kLimitsUsed = 0.95;
/// Of measured cornering, which drivers go well past. Not where the front wheels both drive and turn the car.
constexpr double kPastCornering = 1.1;

/// m/s², from limits in g. What the car gains with speed comes from the air.
double measuredAt(const std::vector<double>& speeds, const std::vector<double>& limits, double speed,
                  double air) {
    double limit = 0.0;
    if (speed <= speeds.front()) {
        limit = limits.front();
    } else if (speed >= speeds.back()) {
        limit = limits.back();
    } else {
        std::size_t i = 1;
        while (speeds[i] < speed)
            i++;
        const double t = (speed - speeds[i - 1]) / (speeds[i] - speeds[i - 1]);
        limit = limits[i - 1] + (limits[i] - limits[i - 1]) * t;
    }
    const double gained = js::max(0.0, limit - limits.front()) * (air / kSeaLevelAir);
    return js::max(0.5, (limits.front() + gained) * kGravity);
}

/// Of a value and those before and after it, the middle one twice. Not yet over 4.
double threeOf(const std::vector<double>& values, std::size_t i) {
    const std::size_t n = values.size();
    return values[around(i, -1, n)] + 2.0 * values[i] + values[around(i, 1, n)];
}

} // namespace

double airDensityAt(double altitude) {
    return 1.225 * js::pow(1.0 - 2.25577e-5 * altitude, 4.25588);
}

RacingLine drivenLine(const CarData& car) {
    return car.autopilot.line == RacingLine::F1 ? RacingLine::F1 : RacingLine::Gt3;
}

OwnLine::OwnLine(const CarData& car, const Track& track, const AutopilotEdges* edges)
    : length_(track.length()), edges_(edges), line_(drivenLine(car)),
      halfTrack_(0.5 * js::max(car.front.track, car.rear.track)), margin_(halfTrack_ + kEdgeRoom),
      kerbShare_(car.autopilot.kerbShare),
      air_(airDensityAt(track.data().baseAltitude)), braking_(car.autopilot.braking),
      airBraking_((car.autopilot.airBraking * air_) / kUsualAir), airSpeed_(car.autopilot.airSpeed),
      limits_(car.autopilot.limits),
      gain_(car.frontWheelDrive && !car.fourWheelDrive ? 1.0 : kPastCornering) {
    speeds_.resize(static_cast<std::size_t>(std::ceil(length_ / kStep)));
    step_ = length_ / static_cast<double>(speeds_.size());
    Bends found = bends(track, true);
    if (limits_) {
        bends_ = std::move(found);
        planMeasured(bends_, {});
    } else {
        speeds_ = plannedByBrakes(found);
    }
}

std::vector<float> OwnLine::plainSpeeds(const Track& track) const {
    return plannedByBrakes(bends(track, false));
}

void OwnLine::plan(std::span<const float> shares) {
    if (!limits_)
        return;
    planMeasured(bends_, shares);
    version_++;
}

std::array<double, 2> OwnLine::range(const TrackSample& sample) const {
    const std::array<double, 2> plain = road(sample);
    return edges_ && kerbShare_ > 0.0 ? onKerbs(sample, plain) : plain;
}

std::array<double, 2> OwnLine::widest(const TrackSample& sample) const {
    return withKerbs(sample, road(sample));
}

/// Only ever wider: a car whose room on a kerb is less keeps to its road
std::array<double, 2> OwnLine::onKerbs(const TrackSample& sample, const std::array<double, 2>& road) const {
    const auto [low, high] = withKerbs(sample, road);
    const double reach = sample.width / 2.0 + halfTrack_ - kFarWheels;
    return {js::min(road[0], js::max(-reach, road[0] + kerbShare_ * js::min(0.0, low - road[0]))),
            js::max(road[1], js::min(reach, road[1] + kerbShare_ * js::max(0.0, high - road[1])))};
}

std::array<double, 2> OwnLine::withKerbs(const TrackSample& sample, const std::array<double, 2>& road) const {
    const double half = sample.width / 2.0;
    auto [low, high] = road;
    if (!edges_)
        return {low - (sample.kerb.left ? kKerbAllowance : 0.0), high + (sample.kerb.right ? kKerbAllowance : 0.0)};
    const std::size_t i = edges_->at(sample.s, length_);
    const bool lipLeft = static_cast<double>(edges_->left[i]) < half - kLip;
    const bool lipRight = static_cast<double>(edges_->right[i]) < half - kLip;
    if (sample.kerb.left && !lipLeft)
        low -= kKerbAllowance;
    if (sample.kerb.right && !lipRight)
        high += kKerbAllowance;
    // On a kerb past the width, out to where it ends
    const auto leftKerb = static_cast<double>(edges_->leftKerb[i]);
    const auto rightKerb = static_cast<double>(edges_->rightKerb[i]);
    if (!lipLeft && leftKerb > 0.0)
        low = js::min(low, -(half + leftKerb - halfTrack_ - kKerbRoom));
    if (!lipRight && rightKerb > 0.0)
        high = js::max(high, half + rightKerb - halfTrack_ - kKerbRoom);
    if (!edges_->leftTall.empty()) {
        const std::size_t k = edges_->tallAt(sample.s, length_);
        const auto left = static_cast<double>(edges_->leftTall[k]);
        const auto right = static_cast<double>(edges_->rightTall[k]);
        if (std::isfinite(left))
            low = js::max(low, -(left - halfTrack_ - kKerbRoom));
        if (std::isfinite(right))
            high = js::min(high, right - halfTrack_ - kKerbRoom);
        if (low > high)
            low = high = 0.5 * (low + high);
    }
    return {low, high};
}

std::array<double, 2> OwnLine::road(const TrackSample& sample) const {
    double left = sample.width / 2.0;
    double right = left;
    if (edges_) {
        const std::size_t i = edges_->at(sample.s, length_);
        left = js::min(left, static_cast<double>(edges_->left[i]));
        right = js::min(right, static_cast<double>(edges_->right[i]));
    }
    const double low = -(left - margin_);
    const double high = right - margin_;
    if (!(low <= high))
        return {0.5 * (low + high), 0.5 * (low + high)};
    return {low, high};
}

double OwnLine::at(const TrackSample& sample) const {
    const auto [low, high] = range(sample);
    return std::clamp(lineOffset(sample, line_), low, high);
}

double OwnLine::at(const TrackSample& sample, double offset) const {
    if (offset == 0.0)
        return at(sample);
    const std::array<double, 2> plain = road(sample);
    if (!edges_ || kerbShare_ <= 0.0)
        return clamp(lineOffset(sample, line_) + offset, plain[0], plain[1]);
    const double line = at(sample);
    return clamp(line + offset, js::min(line, plain[0]), js::max(line, plain[1]));
}

double OwnLine::speedAt(double s) const {
    return alongRing(std::span(speeds_), s, step_);
}

double OwnLine::fullBraking(double speed, double wet) const {
    return (limits_ ? measuredAt(limits_->speeds, limits_->braking, speed, air_)
                    : braking(speed, 1.0) / kBrakesUsed) *
           wet;
}

double OwnLine::brakes(double speed) const {
    return kGravity * (braking_ + airBraking_ * js::min(1.0, js::pow(speed / airSpeed_, 2.0)));
}

double OwnLine::braking(double speed, double wet, double used) const {
    if (limits_)
        return measuredAt(limits_->speeds, limits_->braking, speed, air_) * (used * wet);
    return kBrakesUsed * kGravity * (braking_ + airBraking_ * js::min(1.0, js::pow(speed / airSpeed_, 2.0))) *
           wet;
}

double OwnLine::cornering(double speed) const {
    return measuredAt(limits_->speeds, limits_->cornering, speed, air_) * kLimitsUsed * gain_;
}

OwnLine::Bends OwnLine::bends(const Track& track, bool kerbs) const {
    const std::size_t n = speeds_.size();
    std::vector<TrackSample> samples;
    std::vector<double> offsets;
    for (std::size_t i = 0; i < n; i++) {
        samples.push_back(track.sampleAt(static_cast<double>(i) * step_));
        const auto [low, high] = kerbs ? range(samples.back()) : road(samples.back());
        offsets.push_back(std::clamp(lineOffset(samples.back(), line_), low, high));
    }
    std::vector<GroundPoint> line;
    for (std::size_t i = 0; i < n; i++) {
        const auto near = [&](int by) { return offsets[around(i, by, n)]; };
        const double offset = (near(-2) + 2.0 * near(-1) + 3.0 * offsets[i] + 2.0 * near(1) + near(2)) / 9.0;
        const TrackSample& sample = samples[i];
        line.push_back(
            {sample.position.x + sample.binormal.x * offset, sample.position.z + sample.binormal.z * offset});
    }

    Bends out;
    const int reach = static_cast<int>(js::max(1.0, js::round(kBendReach / step_)));
    const int far = static_cast<int>(js::max(1.0, js::round(kCrestReach / step_)));
    for (std::size_t i = 0; i < n; i++) {
        const GroundPoint& a = line[around(i, -reach, n)];
        const GroundPoint& b = line[i];
        const GroundPoint& c = line[around(i, reach, n)];
        const double cross = (b.x - a.x) * (c.z - b.z) - (b.z - a.z) * (c.x - b.x);
        const double sides = js::hypot(b.x - a.x, b.z - a.z) * js::hypot(c.x - b.x, c.z - b.z) *
                             js::hypot(c.x - a.x, c.z - a.z);
        out.sharpness.push_back((2.0 * std::abs(cross)) / js::max(1e-6, sides));

        const double banking = samples[i].banking * (cross < 0.0 ? -1.0 : 1.0);
        const double into = js::sign(banking) * js::max(0.0, std::abs(banking) - kLevel);
        out.pressing.push_back(js::cos(into));
        out.helping.push_back(kGravity * js::sin(into));

        const auto height = [&](int by) { return samples[around(i, by, n)].position.y; };
        out.crest.push_back(
            js::max(0.0, -(height(far) - 2.0 * height(0) + height(-far)) / js::pow(far * step_, 2.0)));
    }
    return out;
}

void OwnLine::planMeasured(const Bends& bends, std::span<const float> shares) {
    const std::size_t n = speeds_.size();
    const double sideways = limits_->cornering.front() * kLimitsUsed * gain_;
    const double along = limits_->braking.front() * kLimitsUsed;
    std::vector<double> crest(n);
    /// What the road's shape adds to the load, for each kg
    const auto loaded = [&](std::size_t i, double v) {
        return kGravity * (bends.pressing[i] - 1.0) - crest[i] * v * v;
    };
    const auto cornered = [&](std::size_t i, double v) {
        const double share = shares.empty() ? 1.0 : static_cast<double>(shares[i]);
        return js::max(0.5, (cornering(v) + sideways * loaded(i, v)) * share);
    };
    for (std::size_t i = 0; i < n; i++) {
        crest[i] = threeOf(bends.crest, i) / 4.0;
        const double sharpness = js::max(1e-5, threeOf(bends.sharpness, i) / 4.0);
        const auto holds = [&](double v) {
            return cornered(i, v) + bends.helping[i] - v * v * sharpness >= 0.0;
        };
        double low = 1.0;
        double high = kFastest;
        if (holds(kFastest))
            low = kFastest;
        else
            for (int k = 0; k < 22; k++) {
                const double middle = 0.5 * (low + high);
                (holds(middle) ? low : high) = middle;
            }
        speeds_[i] = static_cast<float>(low);
    }
    cornered_ = speeds_;
    // Back from each place to the one before, twice round
    for (std::size_t pass = 0; pass < 2 * n; pass++) {
        const std::size_t i = n - 1 - pass % n;
        const std::size_t next = around(i, 1, n);
        const double v = static_cast<double>(speeds_[next]);
        const double most = cornered(next, v) + bends.helping[next];
        // The way there turns as sharply as the sharper of its ends
        const double used =
            js::max(0.0, v * v * js::max(bends.sharpness[i], bends.sharpness[next]) - bends.helping[next]);
        const double share = js::min(1.0, used / js::max(1e-6, most));
        const double slowing = js::max(0.5, braking(v, 1.0) + along * loaded(next, v)) *
                               std::sqrt(js::max(0.15, 1.0 - share * share));
        speeds_[i] = static_cast<float>(
            js::min(static_cast<double>(speeds_[i]), std::sqrt(v * v + 2.0 * slowing * step_)));
    }
}

std::vector<float> OwnLine::plannedByBrakes(const Bends& bends) const {
    const std::size_t n = speeds_.size();
    std::vector<float> speeds(n);
    const double grip = kCornersOverBrakes * kBrakesUsed * kGravity;
    for (std::size_t i = 0; i < n; i++) {
        const double sharpness = js::max(1e-5, threeOf(bends.sharpness, i) / 4.0);
        const double light = (grip * braking_ * threeOf(bends.crest, i)) / 4.0 / kGravity;
        // The air's part grows with speed up to `airSpeed_`, and then no more
        const double needed = sharpness + light - (grip * airBraking_) / (airSpeed_ * airSpeed_);
        const double pressed = bends.pressing[i];
        const double slow =
            needed > 0.0 ? std::sqrt(js::max(0.0, grip * braking_ * pressed + bends.helping[i]) / needed)
                         : std::numeric_limits<double>::infinity();
        const double fast = std::sqrt(
            js::max(0.0, grip * (braking_ * pressed + airBraking_) + bends.helping[i]) / (sharpness + light));
        speeds[i] = static_cast<float>(js::min(kFastest, slow < airSpeed_ ? slow : fast));
    }
    for (std::size_t pass = 0; pass < 2 * n; pass++) {
        const std::size_t i = n - 1 - pass % n;
        const std::size_t next = around(i, 1, n);
        const double v = static_cast<double>(speeds[next]);
        const double used = js::max(0.0, v * v * bends.sharpness[next] - bends.helping[next]);
        const double most = braking(v, 1.0);
        const double slowing =
            std::sqrt(js::max(0.15 * most * most, most * most - js::pow(used / kCornersOverBrakes, 2.0)));
        speeds[i] = static_cast<float>(
            js::min(static_cast<double>(speeds[i]), std::sqrt(v * v + 2.0 * slowing * step_)));
    }
    return speeds;
}

} // namespace lcd
