#include "sim/suspension.hpp"

#include <cmath>
#include <cstddef>
#include <numbers>

// The web version writes every sum out. The order of each is kept, so don't rearrange them.

namespace lcd {

namespace {

constexpr double kLowest = -0.16;
constexpr double kHighest = 0.16;
constexpr int kSteps = 128;

/// Beyond this travel the solver takes more steps and lets the arms swing further
constexpr double kWideTravel = 0.08;

struct SolverLimits {
    double sine;
    double angle;
    int lowerSteps;
    int upperSteps;
};
constexpr SolverLimits kNarrow{0.45, 0.5, 3, 4};
constexpr SolverLimits kWide{0.85, 0.95, 5, 5};

double within(double x, double limit) {
    return js::max(-limit, js::min(limit, x));
}

/// Each part divided, which rounds differently from Vector3's `/`
Vector3 eachOver(const Vector3& v, double by) {
    return {v.x / by, v.y / by, v.z / by};
}

double orOne(double size) {
    return size > 0.0 ? size : 1.0;
}

/// The speed of a point at `arm` from one that moves at `speed`, on a thing that turns by `spin`
Vector3 speedAt(const Vector3& speed, const Vector3& spin, const Vector3& arm) {
    return {speed.x + spin.y * arm.z - spin.z * arm.y, speed.y + spin.z * arm.x - spin.x * arm.z,
            speed.z + spin.x * arm.y - spin.y * arm.x};
}

/// Once round at most, back to between -pi and pi
double wrapped(double angle) {
    constexpr double pi = std::numbers::pi;
    if (angle > pi)
        return angle - 2.0 * pi;
    if (angle <= -pi)
        return angle + 2.0 * pi;
    return angle;
}

/// A wishbone, which swings about the line through its two points on the body
struct Wishbone {
    Wishbone(const Vector3& front, const Vector3& rear, const Vector3& ball, double shortest)
        : pivot(front), reach(ball - front) {
        const Vector3 line = rear - front;
        axis = eachOver(line, orOne(js::hypot(line.x, line.y, line.z)));
        const double lift = axis.z * reach.x - axis.x * reach.z;
        length = js::max(shortest, std::abs(lift));
        side = lift < 0.0 ? -1.0 : 1.0;
    }

    /// Where its ball joint is from `pivot`, and how that changes with the angle
    struct Swing {
        Vector3 ball;
        Vector3 change;
    };
    Swing swing(double angle) const {
        const double c = js::cos(angle);
        const double s = js::sin(angle);
        const Vector3 sideways = cross(axis, reach);
        const Vector3 along = axis * dot(axis, reach);
        return {reach * c + sideways * s + along * (1.0 - c), reach * -s + sideways * c + along * s};
    }
    /// The first guess
    double angleFor(double travel, const SolverLimits& limits) const {
        return side * js::asin(within(travel / length, limits.sine));
    }

    Vector3 pivot;
    Vector3 axis;
    Vector3 reach;
    double length = 0.0;
    double side = 1.0;
};

/// The ball joint raised by `travel` (Newton's method)
Wishbone::Swing raised(const Wishbone& arm, double travel, const SolverLimits& limits) {
    double angle = arm.angleFor(travel, limits);
    for (int i = 0; i < limits.lowerSteps; i++) {
        const auto [ball, change] = arm.swing(angle);
        const double miss = ball.y - arm.reach.y - travel;
        if (std::abs(change.y) < 1e-4)
            break;
        angle = within(angle - miss / change.y, limits.angle);
    }
    return arm.swing(angle);
}

/// The ball joint at the kingpin's length from the lower one
Wishbone::Swing closed(const Wishbone& arm, double travel, const Vector3& lowerBall,
                       double lengthSquaredThere, const SolverLimits& limits) {
    double angle = arm.angleFor(travel, limits);
    for (int i = 0; i < limits.upperSteps; i++) {
        const auto [ball, change] = arm.swing(angle);
        const Vector3 kingpin = arm.pivot + ball - lowerBall;
        const double miss = lengthSquared(kingpin) - lengthSquaredThere;
        const double slope = 2.0 * dot(kingpin, change);
        if (std::abs(slope) < 1e-6)
            break;
        angle = within(angle - miss / slope, limits.angle);
    }
    return arm.swing(angle);
}

/// From the wheel's centre towards the ground, along the wheel, for its axle's direction
double groundwards(const Vector3& axle) {
    return 1.0 / std::sqrt(js::max(1e-9, 1.0 - axle.y * axle.y));
}

} // namespace

Suspension::Suspension(const SuspensionPoints& points) : points_(points) {
    const Vector3 rod = points.steeringArm - points.rackEnd;
    const double rodLength = js::hypot(rod.x, rod.y, rod.z);
    tieRodSquared_ = rodLength * rodLength;
    const Vector3 arm = points.steeringArm - points.lowerBall;
    armSquared_ = lengthSquared(arm);

    const Wishbone lower(points.lowerFront, points.lowerRear, points.lowerBall, 0.2);
    const Wishbone upper(points.upperFront, points.upperRear, points.upperBall, 0.18);
    const Vector3 kingpinAtRest = points.upperBall - points.lowerBall;
    const double kingpinSquared = lengthSquared(kingpinAtRest);
    const Vector3 directionAtRest = eachOver(
        kingpinAtRest, orOne(points.strut ? js::hypot(kingpinAtRest.x, kingpinAtRest.y, kingpinAtRest.z)
                                          : std::sqrt(kingpinSquared)));

    rows_.reserve(kSteps + 1);
    for (int i = 0; i <= kSteps; i++) {
        const double travel = kLowest + (static_cast<double>(i) / kSteps) * (kHighest - kLowest);
        const SolverLimits& limits = points.strut || std::abs(travel) > kWideTravel ? kWide : kNarrow;
        Row row;
        Upright& upright = row.upright;

        const Wishbone::Swing low = raised(lower, travel, limits);
        upright.lowerBall = lower.pivot + low.ball;
        upright.ballSpeed = eachOver(low.change, std::abs(low.change.y) > 1e-6 ? low.change.y : 1e-6);

        Wishbone::Swing high;
        if (points.strut) {
            row.upperBall = points.upperBall;
        } else {
            high = closed(upper, travel, upright.lowerBall, kingpinSquared, limits);
            row.upperBall = upper.pivot + high.ball;
        }

        const Vector3 kingpin = row.upperBall - upright.lowerBall;
        row.inclination = js::atan2(kingpin.x, js::max(0.05, kingpin.y));
        row.caster = js::atan2(-kingpin.z, js::max(0.05, kingpin.y));
        double squared = lengthSquared(kingpin);
        if (points.strut) {
            squared = js::max(1e-4, squared);
            // It slides along the kingpin, so only what is across turns it
            upright.spin = eachOver(cross(upright.ballSpeed, kingpin), squared);
        } else {
            const double pull = dot(kingpin, high.change);
            const double rate = std::abs(pull) > 1e-9 ? dot(kingpin, upright.ballSpeed) / pull : 0.0;
            upright.spin = eachOver(cross(kingpin, high.change * rate - upright.ballSpeed), squared);
        }
        upright.kingpin = eachOver(kingpin, orOne(std::sqrt(squared)));

        // Turned with the kingpin, the shortest way
        Vector3 axis = cross(directionAtRest, upright.kingpin);
        const double sine = js::hypot(axis.x, axis.y, axis.z);
        const double cosine = dot(directionAtRest, upright.kingpin);
        axis = sine > 1e-12 ? eachOver(axis, sine) : Vector3{1.0, 0.0, 0.0};
        upright.arm = turned(arm, axis, cosine, sine);
        upright.axle = turned({1.0, 0.0, 0.0}, axis, cosine, sine);
        upright.hub = turned(points.lowerBall * -1.0, axis, cosine, sine);

        const TurnedUpright t = turnToRack(upright, points.rackEnd);
        const double down = groundwards(t.axle);
        StraightWheel& straight = row.straight;
        straight.camber = js::asin(within(t.axle.y, 1.0));
        straight.toeIn = js::atan2(-t.axle.z, t.axle.x);
        straight.hub = upright.lowerBall + t.hub;
        straight.down = {t.axle.y * t.axle.x * down, (t.axle.y * t.axle.y - 1.0) * down,
                         t.axle.y * t.axle.z * down};
        straight.hubInwards = t.hubSpeed.x * t.perHubTravel;
        straight.hubForwards = t.hubSpeed.z * t.perHubTravel;
        const Vector3 patch = cross(t.spin, straight.down);
        straight.patchInwards = patch.x * t.perHubTravel;
        straight.patchForwards = patch.z * t.perHubTravel;
        straight.turnPerRack = t.turnPerRack;
        rows_.push_back(row);
    }

    // With 1 m of rack for each radian, moving it by 1 mm shows how far the left wheel turns
    constexpr double nudge = 0.001;
    const double angle = at(0.0, nudge, true, 0.33).steer;
    rackTravel_ = std::abs(angle) > 1e-6 ? nudge / angle : 0.0;
    const double atRest = rowAt(0.0).straight.turnPerRack;
    leverageScale_ = atRest > 0.0 ? 1.0 / atRest : 1.0;
}

/// Turns the upright about its kingpin until the tie rod is as long as it is
Suspension::TurnedUpright Suspension::turnToRack(const Upright& upright, const Vector3& rackEnd) const {
    const Vector3& k = upright.kingpin;
    const Vector3 fromRack = upright.lowerBall - rackEnd;
    const double armAlong = dot(k, upright.arm);
    const double rackAlong = dot(k, fromRack);
    const double p = dot(fromRack, upright.arm) - rackAlong * armAlong;
    const double q = dot(fromRack, cross(k, upright.arm));
    const double wanted =
        0.5 * (tieRodSquared_ - lengthSquared(fromRack) - armSquared_) - rackAlong * armAlong;
    const double size = js::hypot(p, q);
    double angle = 0.0;
    if (size > 1e-9) {
        // It fits at two angles: the smaller one
        const double middle = js::atan2(q, p);
        const double spread = js::acos(within(wanted / size, 1.0));
        const double a = wrapped(middle + spread);
        const double b = wrapped(middle - spread);
        angle = std::abs(a) < std::abs(b) ? a : b;
    }
    const double cosine = js::cos(angle);
    const double sine = js::sin(angle);

    TurnedUpright t;
    const Vector3 arm = turned(upright.arm, k, cosine, sine);
    t.axle = turned(upright.axle, k, cosine, sine);
    t.hub = turned(upright.hub, k, cosine, sine);

    // The tie rod's outer end may move only across the rod, which tells how fast the upright turns with
    // travel
    const Vector3 rod = upright.lowerBall + arm - rackEnd;
    const Vector3 armSpeed = speedAt(upright.ballSpeed, upright.spin, arm);
    const double grip = dot(rod, cross(k, arm));
    const bool holds = std::abs(grip) > 1e-9;
    const double rate = holds ? -dot(rod, armSpeed) / grip : 0.0;
    t.turnPerRack = holds ? std::abs(rod.x / grip) : 0.0;
    t.spin = upright.spin + k * rate;
    t.hubSpeed = speedAt(upright.ballSpeed, t.spin, t.hub);
    t.perHubTravel = 1.0 / (std::abs(t.hubSpeed.y) > 0.2 ? t.hubSpeed.y : 1.0);
    return t;
}

Suspension::Row Suspension::between(const Row& a, const Row& b, double t) {
    const auto number = [t](double from, double to) { return from + (to - from) * t; };
    const Upright& ua = a.upright;
    const Upright& ub = b.upright;
    const StraightWheel& sa = a.straight;
    const StraightWheel& sb = b.straight;
    return {.upperBall = lerp(a.upperBall, b.upperBall, t),
            .inclination = number(a.inclination, b.inclination),
            .caster = number(a.caster, b.caster),
            .upright = {.lowerBall = lerp(ua.lowerBall, ub.lowerBall, t),
                        .kingpin = lerp(ua.kingpin, ub.kingpin, t),
                        .arm = lerp(ua.arm, ub.arm, t),
                        .hub = lerp(ua.hub, ub.hub, t),
                        .axle = lerp(ua.axle, ub.axle, t),
                        .ballSpeed = lerp(ua.ballSpeed, ub.ballSpeed, t),
                        .spin = lerp(ua.spin, ub.spin, t)},
            .straight = {.camber = number(sa.camber, sb.camber),
                         .toeIn = number(sa.toeIn, sb.toeIn),
                         .hub = lerp(sa.hub, sb.hub, t),
                         .down = lerp(sa.down, sb.down, t),
                         .hubInwards = number(sa.hubInwards, sb.hubInwards),
                         .hubForwards = number(sa.hubForwards, sb.hubForwards),
                         .patchInwards = number(sa.patchInwards, sb.patchInwards),
                         .patchForwards = number(sa.patchForwards, sb.patchForwards),
                         .turnPerRack = number(sa.turnPerRack, sb.turnPerRack)}};
}

Suspension::Row Suspension::rowAt(double travel) const {
    constexpr double perMetre = kSteps / (kHighest - kLowest);
    const double place = (travel - kLowest) * perMetre;
    auto index = static_cast<std::size_t>(place);
    if (index >= kSteps)
        index = kSteps - 1;
    return between(rows_[index], rows_[index + 1], place - static_cast<double>(index));
}

WheelStance Suspension::at(double travel, double steer, bool left, double radius) const {
    const double z = js::max(kLowest, js::min(kHighest, std::isfinite(travel) ? travel : 0.0));
    const double r = js::max(0.1, std::isfinite(radius) ? radius : 0.33);
    const Row row = rowAt(z);
    const Vector3& ball = row.upright.lowerBall;
    const Vector3 kingpin = row.upperBall - ball;

    WheelStance pose;
    pose.inclination = row.inclination;
    pose.caster = row.caster;
    pose.springLeverage = js::max(0.85, js::min(1.28, 1.0 + points_.leverageGrowth * z));

    const double outwards = left ? -1.0 : 1.0;
    double turnPerRack = 0.0;
    if (steer == 0.0) {
        const StraightWheel& wheel = row.straight;
        pose.camber = wheel.camber;
        pose.steer = outwards * wheel.toeIn;
        pose.hubInwards = wheel.hubInwards;
        pose.hubForwards = wheel.hubForwards;
        pose.patchInwards = wheel.hubInwards + r * wheel.patchInwards;
        pose.patchForwards = wheel.hubForwards + r * wheel.patchForwards;
        turnPerRack = wheel.turnPerRack;
    } else {
        // The rack moves both tie rods the same way, so towards one wheel and away from the other
        Vector3 rackEnd = points_.rackEnd;
        rackEnd.x += outwards * (steer * rackTravel_);
        const TurnedUpright t = turnToRack(row.upright, rackEnd);
        const Vector3 hub = ball + t.hub;
        pose.steeringDrop = row.straight.hub.y - hub.y;
        pose.camber = js::asin(within(t.axle.y, 1.0));
        pose.steer = outwards * js::atan2(-t.axle.z, t.axle.x);

        const double down = groundwards(t.axle);
        const Vector3 toPatch{r * t.axle.y * t.axle.x * down, r * (t.axle.y * t.axle.y - 1.0) * down,
                              r * t.axle.y * t.axle.z * down};
        const Vector3 patchSpeed = speedAt(t.hubSpeed, t.spin, toPatch);
        pose.patchInwards = patchSpeed.x * t.perHubTravel;
        pose.patchForwards = patchSpeed.z * t.perHubTravel;
        pose.hubInwards = t.hubSpeed.x * t.perHubTravel;
        pose.hubForwards = t.hubSpeed.z * t.perHubTravel;
        turnPerRack = t.turnPerRack;
    }

    // Of the wheel straight ahead: the steering's torque turns it about the kingpin itself
    const Vector3 patch = row.straight.hub + row.straight.down * r;
    const double toGround = (patch.y - ball.y) * (1.0 / js::max(0.05, kingpin.y));
    pose.scrub = ball.x + toGround * kingpin.x - patch.x;
    pose.trail = ball.z + toGround * kingpin.z - patch.z;
    if (turnPerRack != 0.0)
        pose.steeringLeverage = js::min(1.65, js::max(0.55, turnPerRack * leverageScale_));
    return pose;
}

} // namespace lcd
