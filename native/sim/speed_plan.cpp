#include "sim/speed_plan.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

constexpr double kGravity = 9.81;

// Where the samples are farther apart than this, the plan has some between them, at most so far apart (m)
constexpr double kFarApart = 6.0;
constexpr double kFineStep = 4.5;
/// The line's bend is taken from points this far before and after (m)
constexpr double kBendReach = 9.0;

/// How far ahead a braking zone looks (m)
constexpr double kZoneReach = 13.5;
// Shares of what the car can brake
constexpr double kHardBraking = 0.52;
constexpr double kLightBraking = 0.2;

double catmullRom(double p0, double p1, double p2, double p3, double t) {
    const double t2 = t * t;
    const double t3 = t2 * t;
    return 0.5 * (2.0 * p1 + (-p0 + p2) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
                  (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
}

/// A point of the line, and the road under it
struct Point {
    double x = 0.0;
    double z = 0.0;
    double banking = 0.0;
    double slope = 0.0;
    /// 1/m, 0 in a dip
    double crest = 0.0;
    /// To the next one (m)
    double step = 0.0;
    /// 1/m, + to the right, and its size
    double bend = 0.0;
    double sharpness = 0.0;
    // Gravity's parts: onto the road, and into the corner
    double pressing = 0.0;
    double helping = 0.0;
};

void measureSteps(std::vector<Point>& points) {
    for (std::size_t i = 0; i < points.size(); i++) {
        const Point& next = points[around(i, 1, points.size())];
        points[i].step = js::max(0.1, js::hypot(next.x - points[i].x, next.z - points[i].z));
    }
}

double lengthOf(const std::vector<Point>& points) {
    double length = 0.0;
    for (const Point& point : points)
        length += point.step;
    return length;
}

/// The line through the samples
std::vector<Point> lineThrough(std::span<const TrackSample> samples, RacingLine line, bool hills) {
    std::vector<Point> out(samples.size());
    for (std::size_t i = 0; i < samples.size(); i++) {
        const TrackSample& sample = samples[i];
        const double offset = lineOffset(sample, line);
        out[i].x = sample.position.x + sample.binormal.x * offset;
        out[i].z = sample.position.z + sample.binormal.z * offset;
        out[i].banking = sample.banking;
        out[i].slope = hills ? sample.slopeSin : 0.0;
        out[i].crest = hills ? js::max(0.0, -sample.verticalCurvature) : 0.0;
    }
    measureSteps(out);
    return out;
}

/// `parts` points for each one
std::vector<Point> divided(const std::vector<Point>& points, int parts) {
    std::vector<Point> out;
    out.reserve(points.size() * static_cast<std::size_t>(parts));
    const std::size_t n = points.size();
    for (std::size_t i = 0; i < n; i++) {
        const Point& before = points[around(i, -1, n)];
        const Point& a = points[i];
        const Point& b = points[around(i, 1, n)];
        const Point& after = points[around(i, 2, n)];
        out.push_back(a);
        for (int q = 1; q < parts; q++) {
            const double t = static_cast<double>(q) / parts;
            Point& point = out.emplace_back();
            point.x = catmullRom(before.x, a.x, b.x, after.x, t);
            point.z = catmullRom(before.z, a.z, b.z, after.z, t);
            point.banking = a.banking + (b.banking - a.banking) * t;
            point.slope = a.slope + (b.slope - a.slope) * t;
            point.crest = a.crest + (b.crest - a.crest) * t;
        }
    }
    measureSteps(out);
    return out;
}

/// Through three points: 1 over the circle's radius
double bendThrough(const Point& a, const Point& b, const Point& c) {
    const double abx = b.x - a.x;
    const double abz = b.z - a.z;
    const double bcx = c.x - b.x;
    const double bcz = c.z - b.z;
    const double cross = abx * bcz - abz * bcx;
    const double sides = js::hypot(abx, abz) * js::hypot(bcx, bcz) * js::hypot(c.x - a.x, c.z - a.z);
    return sides > 1e-9 ? (2.0 * cross) / sides : 0.0;
}

/// @param reach to the points the bend is taken from
void measureBends(std::vector<Point>& points, int reach, bool fine) {
    const std::size_t n = points.size();
    std::vector<double> raw(n);
    for (std::size_t i = 0; i < n; i++)
        raw[i] = bendThrough(points[around(i, -reach, n)], points[i], points[around(i, reach, n)]);
    for (std::size_t i = 0; i < n; i++) {
        Point& point = points[i];
        const auto near = [&](int by) { return raw[around(i, by, n)]; };
        if (fine) {
            point.bend = 0.25 * (near(-1) + 2.0 * raw[i] + near(1));
            point.sharpness = 0.25 * (std::abs(near(-1)) + 2.0 * std::abs(raw[i]) + std::abs(near(1)));
        } else {
            point.bend = (near(-2) + 2.0 * near(-1) + 3.0 * raw[i] + 2.0 * near(1) + near(2)) / 9.0;
            point.sharpness = std::abs(point.bend);
        }
        const double way = point.bend != 0.0 ? point.bend : raw[i] != 0.0 ? raw[i] : 1.0;
        const double into = point.banking * js::sign(way);
        point.pressing = kGravity * js::cos(into);
        point.helping = kGravity * js::sin(into);
    }
}

/// The plan on the line's own points
class Planner {
public:
    Planner(const SpeedModel& car, const std::vector<Point>& points) : car_(car), points_(points) {}

    /// Through each point's bend, whatever comes before and after
    std::vector<double> cornering() const {
        std::vector<double> speeds;
        speeds.reserve(points_.size());
        const bool simple = car_.loadLoss == 0.0 && car_.downforceAt.empty();
        for (const Point& point : points_)
            speeds.push_back(simple ? solved(point) : searched(point));
        return speeds;
    }

    /// Lowers the speeds to those from which the car can brake
    void brake(std::vector<double>& speeds) const {
        const std::size_t n = points_.size();
        for (std::size_t i = n; i-- > 0;) {
            const Point& point = points_[i];
            const double next = speeds[around(i, 1, n)];
            const auto from = [&](double braking) {
                return js::min(speeds[i], std::sqrt(next * next + 2.0 * braking * point.step));
            };
            const double guess = from(braking(point, next));
            speeds[i] = from(braking(point, 0.5 * (next + guess)));
        }
    }

    /// Lowers them to those the car can reach
    void accelerate(std::vector<double>& speeds) const {
        const std::size_t n = points_.size();
        for (std::size_t i = 0; i < n; i++) {
            const Point& point = points_[i];
            const double v = speeds[i];
            double& next = speeds[around(i, 1, n)];
            const double traction =
                friction(car_.frictionAlong, v) *
                js::max(0.0, car_.rearWeight * (kGravity - point.crest * v * v) +
                                 (car_.rearDownforce * downforceAt(car_, v) * v * v) / car_.mass);
            const double power = car_.power / (car_.mass * js::max(5.0, v));
            const double gain = js::min(traction, power) * leftAlong(point, v) -
                                (car_.drag * v * v) / car_.mass - kGravity * point.slope;
            next = js::min(next, std::sqrt(js::max(0.0, v * v + 2.0 * gain * point.step)));
        }
    }

private:
    double friction(double friction, double speed) const { return frictionAt(car_, friction, speed); }

    double solved(const Point& point) const {
        const double air = (car_.frictionSideways * car_.downforce) / car_.mass;
        const double needed = point.sharpness + car_.frictionSideways * point.crest - air;
        if (!(needed > 1e-7))
            return car_.fastest;
        const double grip = car_.frictionSideways * point.pressing + point.helping;
        return js::min(car_.fastest, std::sqrt(js::max(0.0, grip / needed)));
    }

    double searched(const Point& point) const {
        const auto holds = [&](double v) {
            return mostSideways(point, v) + point.helping - v * v * point.sharpness >= 0.0;
        };
        if (holds(car_.fastest))
            return car_.fastest;
        double low = 0.0;
        double high = car_.fastest;
        for (int i = 0; i < 28; i++) {
            const double middle = 0.5 * (low + high);
            (holds(middle) ? low : high) = middle;
        }
        return low;
    }

    /// m/s²
    double mostSideways(const Point& point, double v) const {
        return friction(car_.frictionSideways, v) *
               js::max(0.0,
                       point.pressing - point.crest * v * v + (downforceAt(car_, v) * v * v) / car_.mass);
    }

    /// What cornering leaves of the grip along the car
    double leftAlong(const Point& point, double v) const {
        const double used = js::max(0.0, v * v * point.sharpness - point.helping);
        const double share = js::min(1.0, used / js::max(1e-6, mostSideways(point, v)));
        return js::pow(js::max(0.0, 1.0 - share * share), 0.75);
    }

    /// m/s²
    double braking(const Point& point, double v) const {
        const double tyres =
            friction(car_.frictionAlong, v) *
            js::max(0.0, kGravity - point.crest * v * v + (downforceAt(car_, v) * v * v) / car_.mass);
        return js::max(0.5, js::min(tyres, car_.mostBraking / car_.mass) * leftAlong(point, v) +
                                (car_.drag * v * v) / car_.mass + kGravity * point.slope);
    }

    const SpeedModel& car_;
    const std::vector<Point>& points_;
};

} // namespace

double downforceAt(const SpeedModel& car, double speed) {
    const std::vector<double>& table = car.downforceAt;
    if (table.empty())
        return car.downforce;
    const double x = js::min(static_cast<double>(table.size()) - 1.001, js::max(0.0, speed / 5.0));
    const auto i = static_cast<std::size_t>(x);
    return table[i] + (table[i + 1] - table[i]) * (x - std::floor(x));
}

double frictionAt(const SpeedModel& car, double friction, double speed) {
    if (car.loadLoss == 0.0)
        return friction;
    const double load = 1.0 + (downforceAt(car, speed) * speed * speed) / (car.mass * kGravity);
    return friction * js::pow(load, -car.loadLoss);
}

SpeedModel withGrip(SpeedModel car, double share) {
    car.frictionSideways *= share;
    car.frictionAlong *= share;
    return car;
}

double lineOffset(const TrackSample& sample, RacingLine line) {
    const double offset = line == RacingLine::F1    ? sample.racingLine
                          : line == RacingLine::Gt3 ? sample.racingLineGt3
                                                    : sample.racingLineRoad.value_or(sample.racingLineGt3);
    return offset * sample.width * kLineWidthShare;
}

const SpeedModel& formula1Model() {
    // With its usual wings, in air of 1.06 kg/m³. From `createLc26ProfileCarModel`, which works the
    // downforce out from the wings and the springs; tests/track_test.cpp would notice a change there.
    static const SpeedModel model{
        .mass = 808.0,
        .downforce = 2.802744901612588,
        .drag = 0.8809767841750002,
        .rearDownforce = 0.5347758357386296,
        .rearWeight = 0.546,
        .frictionSideways = 1.66,
        .frictionAlong = 1.65,
        .mostBraking = 33308.607123331894,
        .power = 650'000.0,
        .fastest = 95.0,
        .loadLoss = 0.1,
        .downforceAt = {2.3803315954694417, 2.3815247396938175, 2.3851127420175193, 2.391121469764515,
                        2.399594568553131,  2.4103116694718913, 2.4768551802154803, 2.570902360388035,
                        2.6887514728155297, 2.7679172937051173, 2.7819123635829093, 2.7965328508711442,
                        2.8127247681131946, 2.731695830717323,  2.6075802045225056, 2.5012076509411414,
                        2.39541543264603,   2.286764357509796,  2.1655115716275426, 1.720980180971394,
                        1.6514634642521995},
    };
    return model;
}

SpeedPlan planSpeeds(std::span<const TrackSample> samples, const SpeedModel& car, RacingLine line,
                     bool hills) {
    const std::vector<Point> coarse = lineThrough(samples, line, hills);
    const double length = lengthOf(coarse);
    const double step = length / static_cast<double>(coarse.size());
    const bool fine = step > kFarApart;
    const int parts = fine ? static_cast<int>(std::ceil(step / kFineStep)) : 1;
    std::vector<Point> points = divided(coarse, parts);
    const std::size_t n = points.size();
    const double fineStep = length / static_cast<double>(n);
    const double reach = js::max(1.0, js::round(kBendReach / js::max(0.5, fineStep)));
    measureBends(points, fine ? static_cast<int>(reach) : 2, fine);

    const Planner planner(car, points);
    std::vector<double> speeds = planner.cornering();
    std::vector<double> limits = speeds;
    // Over the line and round again
    for (int pass = 0; pass < 2; pass++)
        planner.brake(limits);
    for (int pass = 0; pass < 3; pass++) {
        planner.brake(speeds);
        planner.accelerate(speeds);
    }

    SpeedPlan out;
    for (std::size_t i = 0; i < coarse.size(); i++) {
        // The slowest nearby
        const std::size_t middle = i * static_cast<std::size_t>(parts);
        double speed = speeds[middle];
        double limit = limits[middle];
        for (int q = -((parts - 1) / 2); q <= parts / 2; q++) {
            speed = std::min(speed, speeds[around(middle, q, n)]);
            limit = std::min(limit, limits[around(middle, q, n)]);
        }
        out.speed.push_back(speed);
        out.brakingLimit.push_back(limit);
        out.steps.push_back(coarse[i].step);
    }
    return out;
}

double brakingZone(std::span<const double> speeds, std::size_t sample) {
    const double drop = speeds[sample] - speeds[around(sample, 3, speeds.size())];
    return drop > 4.2 ? 1.0 : drop > 1.6 ? 0.5 : 0.0;
}

BrakingGuide brakingGuide(std::span<const TrackSample> samples, const SpeedModel& car, RacingLine line) {
    BrakingGuide out{
        .plan = planSpeeds(samples, car, line, true), .zones = {}, .car = car, .line = line, .slopes = {}};
    for (const TrackSample& sample : samples)
        out.slopes.push_back(sample.slopeSin);
    gradeZones(out);
    return out;
}

void gradeZones(BrakingGuide& guide, double grip, double massRatio) {
    const std::vector<double>& steps = guide.plan.steps;
    const SpeedModel& car = guide.car;
    const std::size_t n = steps.size();
    double length = 0.0;
    for (const double step : steps)
        length += step;
    const double step = length / static_cast<double>(n);
    const int reach = static_cast<int>(js::max(1.0, js::round(kZoneReach / js::max(0.5, step))));
    const double mass = car.mass * massRatio;
    guide.zones.resize(n);
    for (std::size_t i = 0; i < n; i++) {
        const double v = guide.plan.speed[i];
        const double then = guide.plan.speed[around(i, reach, n)];
        double distance = 0.0;
        for (int k = 0; k < reach; k++)
            distance += steps[around(i, k, n)];
        const double needed = (v * v - then * then) / (2.0 * js::max(0.1, distance));
        const double tyres =
            grip * frictionAt(car, car.frictionAlong, v) * (kGravity + (downforceAt(car, v) * v * v) / mass);
        const double most = js::max(0.5, js::min(tyres, car.mostBraking / mass) + (car.drag * v * v) / mass +
                                             kGravity * guide.slopes[i]);
        guide.zones[i] = needed > kHardBraking * most ? 1.0 : needed > kLightBraking * most ? 0.5 : 0.0;
    }
}

} // namespace lcd
