#include "sim/live_guide.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

constexpr double kGravity = 9.81;

/// Of the readings (s)
constexpr double kSmoothing = 3.0;
/// The guide is worked out again once the grip or the mass has moved by so much, and no sooner than this (s)
constexpr double kMoved = 0.004;
constexpr double kAtMostEvery = 0.25;

/// Farther on, the marks show the guide's zones (m)
constexpr double kLooksAhead = 340.0;
/// Until the brakes bite (s)
constexpr double kReaction = 0.12;

std::optional<double> reading(std::optional<double> value, double low, double high) {
    return value && std::isfinite(*value) ? std::optional(std::clamp(*value, low, high)) : std::nullopt;
}

/// What the tyres brake with at a speed, before any cornering (m/s²)
double tyreBraking(const SpeedModel& car, double v, double grip, double massRatio) {
    const double mass = car.mass * massRatio;
    return js::min(grip * frictionAt(car, car.frictionAlong, v) *
                       (kGravity + (downforceAt(car, v) * v * v) / mass),
                   car.mostBraking / mass);
}

/// The grip sideways at a speed, of the planned car's at `planned`
double sidewaysShare(const SpeedModel& car, double planned, double v, double grip, double massRatio) {
    const double then = frictionAt(car, car.frictionSideways, planned) *
                        (kGravity + (downforceAt(car, planned) * planned * planned) / car.mass);
    const double now = grip * frictionAt(car, car.frictionSideways, v) *
                       (kGravity + (downforceAt(car, v) * v * v) / (car.mass * massRatio));
    return then > 1e-9 ? now / then : 1.0;
}

/// A list of the lap's samples at a place between two of them
double valueAt(const std::vector<double>& values, double s, double length) {
    const std::size_t n = values.size();
    const double x = (wrap(s, length) / length) * static_cast<double>(n);
    const std::size_t i = static_cast<std::size_t>(std::floor(x)) % n;
    return values[i] + (values[(i + 1) % n] - values[i]) * (x - std::floor(x));
}

} // namespace

void WetGuideShare::follow(double grip, bool tyresChanged) {
    const double wanted = js::max(8.0, js::min(20.0, grip * 20.0));
    if (tyresChanged || !(std::abs(wanted - share_) < 0.75))
        share_ = static_cast<int>(js::round(wanted));
}

CarGuides::CarGuides(const CarData& car, std::span<const TrackSample> samples)
    // The web's formula 1 car's for one without a plan's numbers
    : car_(car.planning.value_or(formula1Model())), line_(drivenLine(car)), samples_(samples) {}

const BrakingGuide& CarGuides::at(int share) {
    const auto found = made_.find(share);
    if (found != made_.end())
        return found->second;
    return made_
        .emplace(share, brakingGuide(samples_, share == 20 ? car_ : withGrip(car_, share / 20.0), line_))
        .first->second;
}

void GuideCondition::update(std::optional<double> grip, std::optional<double> massRatio, double seconds) {
    const std::optional<double> g = reading(grip, 0.4, 1.2);
    const std::optional<double> m = reading(massRatio, 0.6, 1.6);
    if (!begun_) {
        begun_ = g || m;
        grip_ = g.value_or(grip_);
        massRatio_ = m.value_or(massRatio_);
        return;
    }
    const double share = 1.0 - js::exp(-js::max(0.0, seconds) / kSmoothing);
    if (g)
        grip_ += (*g - grip_) * share;
    if (m)
        massRatio_ += (*m - massRatio_) * share;
}

void rescale(const BrakingGuide& own, double grip, double massRatio, BrakingGuide& out) {
    out = own;
    if (grip == 1.0 && massRatio == 1.0)
        return;
    const SpeedModel& car = own.car;
    const std::vector<double>& limits = own.plan.brakingLimit;
    const std::vector<double>& steps = own.plan.steps;
    std::vector<double>& live = out.plan.brakingLimit;
    const std::size_t n = limits.size();
    const double mass = car.mass * massRatio;

    // Where the own limit doesn't brake for what comes, it is what the corner allows: that goes with the grip
    // sideways, at the new speed
    for (std::size_t i = 0; i < n; i++) {
        const double limit = limits[i];
        if (limit > limits[(i + 1) % n] + 1e-9 || limit >= car.fastest - 1e-6) {
            live[i] = car.fastest;
            continue;
        }
        double v = limit;
        for (int k = 0; k < 4; k++)
            v = limit * std::sqrt(js::max(0.0, sidewaysShare(car, limit, v, grip, massRatio)));
        live[i] = js::min(car.fastest, v);
    }

    // Back from each corner. What the own guide brakes with is the tyres' share, which goes with the grip,
    // the drag's, which falls with the mass, and the slope's.
    for (int pass = 0; pass < 2; pass++) {
        for (std::size_t back = 0; back < n; back++) {
            const std::size_t i = n - 1 - back;
            const std::size_t j = (i + 1) % n;
            const double distance = steps[i];
            const double after = live[j];
            const double slope = kGravity * own.slopes[i];
            double share = 1.0;
            if (limits[i] > limits[j] + 1e-9) {
                const double v = 0.5 * (limits[i] + limits[j]);
                const double taken =
                    (limits[i] * limits[i] - limits[j] * limits[j]) / (2.0 * js::max(0.1, distance));
                const double tyres = taken - (car.drag * v * v) / car.mass - slope;
                const double all = tyreBraking(car, v, 1.0, 1.0);
                share = all > 1e-6 ? std::clamp(tyres / all, 0.0, 1.0) : 1.0;
            }
            double speed = after;
            for (int k = 0; k < 2; k++) {
                const double v = 0.5 * (after + speed);
                const double braking = js::max(0.5, share * tyreBraking(car, v, grip, massRatio) +
                                                        (car.drag * v * v) / mass + slope);
                speed = std::sqrt(after * after + 2.0 * braking * distance);
            }
            if (speed < live[i])
                live[i] = speed;
        }
    }

    // On from the slowest place, as the own guide speeds up
    const std::vector<double>& speeds = own.plan.speed;
    std::vector<double>& to = out.plan.speed;
    const auto start = static_cast<std::size_t>(std::ranges::min_element(live) - live.begin());
    to[start] = js::min(
        live[start], speeds[start] * std::sqrt(js::max(0.0, sidewaysShare(car, speeds[start], speeds[start],
                                                                          grip, massRatio))));
    double pushing = 0.0;
    for (std::size_t k = 0; k + 1 < n; k++) {
        const std::size_t i = (start + k) % n;
        const std::size_t j = (i + 1) % n;
        if (speeds[j] > speeds[i] + 1e-9)
            pushing = (speeds[j] * speeds[j] - speeds[i] * speeds[i]) / (2.0 * js::max(0.1, steps[i]));
        const double reached = std::sqrt(to[i] * to[i] + 2.0 * (pushing / massRatio) * steps[i]);
        to[j] = js::min(js::min(live[j], car.fastest), reached);
    }

    gradeZones(out, grip, massRatio);
}

const BrakingGuide& LiveGuide::update(const BrakingGuide& own, const GuideReading& reading, double seconds,
                                      bool follow) {
    if (!follow) {
        own_ = nullptr;
        return own;
    }
    condition_.update(reading.grip,
                      reading.mass > 0.0 ? std::optional(reading.mass / own.car.mass) : std::nullopt,
                      seconds);
    since_ += js::max(0.0, seconds);
    const double grip = condition_.grip();
    const double massRatio = condition_.massRatio();
    const bool moved = std::abs(grip - grip_) >= kMoved || std::abs(massRatio - massRatio_) >= kMoved;
    if (own_ != &own || (moved && since_ >= kAtMostEvery)) {
        own_ = &own;
        // This near, it is the planned car
        grip_ = std::abs(grip - 1.0) < kMoved ? 1.0 : grip;
        massRatio_ = std::abs(massRatio - 1.0) < kMoved ? 1.0 : massRatio;
        rescale(own, grip_, massRatio_, live_);
        since_ = 0.0;
        solved_++;
    }
    return live_;
}

double plannedSpeed(const BrakingGuide& guide, double s, double length) {
    return valueAt(guide.plan.speed, s, length);
}

double brakingUrgency(const BrakingGuide& guide, double length, double s, double speed, double at,
                      double warning) {
    const double ahead = std::fmod(at - s + length, length);
    const auto zone = [&] {
        const std::size_t n = guide.zones.size();
        const double sample = js::round(wrap(at, length) / (length / static_cast<double>(n)));
        return guide.zones[static_cast<std::size_t>(sample) % n];
    };
    if (ahead > kLooksAhead)
        return zone();
    const auto limitAt = [&](double place) { return valueAt(guide.plan.brakingLimit, place, length); };
    const double last = at + speed * kReaction;
    if (speed > limitAt(last) + 0.5)
        return 1.0;
    const double warned = speed * warning;
    for (double on = 5.0; on <= warned; on += 5.0)
        if (speed > limitAt(last + on) + 0.5)
            return 0.35 + 0.6 * (1.0 - on / warned);
    // While it still speeds up towards a zone it is told of it, unless it couldn't get too fast on the way
    if (ahead > 30.0 && speed > 12.0 && std::sqrt(speed * speed + 2.0 * 8.0 * ahead) > limitAt(last) + 0.5) {
        const double level = zone();
        if (level >= 0.5)
            return level >= 1.0 ? 0.55 : 0.38;
    }
    return 0.0;
}

} // namespace lcd
