#include "sim/car_contact.hpp"

#include "core/jsmath.hpp"
#include "sim/car_outline.hpp"
#include "sim/vehicle_parts.hpp"

#include <cmath>
#include <limits>

namespace lcd {

namespace {

/// Cars further than this above one another don't touch (m)
constexpr double kOver = 1.4;
/// Boxes inside each other part by no more than this each, and by a little more than they have to (m)
constexpr double kMostApart = 0.25;
constexpr double kClear = 0.012;
/// No car is lighter, nor easier to turn
constexpr double kLeastMass = 100.0;

double dot(GroundPoint a, GroundPoint b) {
    return a.x * b.x + a.z * b.z;
}
/// How much `force` at `arm` turns to the left
double turns(GroundPoint arm, GroundPoint force) {
    return arm.z * force.x - arm.x * force.z;
}
GroundPoint times(GroundPoint a, double k) {
    return {a.x * k, a.z * k};
}
GroundPoint leftOf(GroundPoint forward) {
    return {forward.z, -forward.x};
}
/// How far a car's box goes from its centre along a direction
double extent(const ContactBody& car, GroundPoint along) {
    return car.box.halfLength * std::abs(dot(along, car.forward)) +
           car.box.halfWidth * std::abs(dot(along, leftOf(car.forward)));
}
GroundPoint centreOf(const ContactBody& car) {
    return {car.at.x + car.forward.x * car.box.ahead, car.at.z + car.forward.z * car.box.ahead};
}
/// Of a point of the car, from its centre of mass
GroundPoint velocityAt(const ContactBody& car, GroundPoint arm) {
    return {car.velocity.x + car.turning * arm.z, car.velocity.z - car.turning * arm.x};
}

} // namespace

double ContactBox::reach() const {
    return js::hypot(halfLength + std::abs(ahead), halfWidth);
}

ContactBox boxAround(std::span<const GroundPoint> outline) {
    if (outline.empty())
        return {};
    double half = 0.0;
    double front = -std::numeric_limits<double>::infinity();
    double rear = std::numeric_limits<double>::infinity();
    for (const GroundPoint& p : outline) {
        half = js::max(half, std::abs(p.x));
        front = js::max(front, p.z);
        rear = js::min(rear, p.z);
    }
    return {.halfLength = 0.5 * (front - rear), .halfWidth = half, .ahead = 0.5 * (front + rear)};
}

ContactBox contactBoxOf(const CarData& car, const Compound& tyres) {
    return car.chassis.plan.empty() ? ContactBox{} : boxAround(carOutline(car, tyres));
}

GroundPoint noseOf(const Quaternion& q) {
    const double x = 2.0 * (q.x * q.z + q.w * q.y);
    const double z = 1.0 - 2.0 * (q.x * q.x + q.y * q.y);
    const double size = orElse(js::hypot(x, z), 1.0);
    return {x / size, z / size};
}

std::optional<CarContact> contactOf(const ContactBody& a, const ContactBody& b, double bounce,
                                    double friction) {
    // Written so that a car whose place isn't a number touches nothing
    if (!(std::abs(a.height - b.height) <= kOver))
        return std::nullopt;
    const GroundPoint from = centreOf(a);
    const GroundPoint other = centreOf(b);
    const GroundPoint between{other.x - from.x, other.z - from.z};
    const double most =
        js::hypot(a.box.halfLength, a.box.halfWidth) + js::hypot(b.box.halfLength, b.box.halfWidth);
    if (!(dot(between, between) <= most * most))
        return std::nullopt;

    // Boxes are apart if they are along any of their sides
    double depth = std::numeric_limits<double>::infinity();
    GroundPoint normal;
    for (const GroundPoint side : {a.forward, leftOf(a.forward), b.forward, leftOf(b.forward)}) {
        const double size = js::hypot(side.x, side.z);
        if (size < 1e-6)
            continue;
        const GroundPoint along{side.x / size, side.z / size};
        const double apart = dot(between, along);
        const double inside = extent(a, along) + extent(b, along) - std::abs(apart);
        if (inside <= 0.0)
            return std::nullopt;
        if (inside < depth) {
            depth = inside;
            normal = times(along, apart >= 0.0 ? 1.0 : -1.0);
        }
    }

    // In the middle of where they overlap, along the contact and across it
    const double out = extent(a, normal) - 0.5 * depth;
    const GroundPoint across{-normal.z, normal.x};
    const double ofA = extent(a, across);
    const double ofB = extent(b, across);
    const double aside = dot(between, across);
    const double along = 0.5 * (js::max(-ofA, aside - ofB) + js::min(ofA, aside + ofB));
    CarContact hit;
    hit.depth = depth;
    hit.normal = normal;
    hit.at = {from.x + normal.x * out + across.x * along, from.z + normal.z * out + across.z * along};

    const GroundPoint armA{hit.at.x - a.at.x, hit.at.z - a.at.z};
    const GroundPoint armB{hit.at.x - b.at.x, hit.at.z - b.at.z};
    const GroundPoint ofPointA = velocityAt(a, armA);
    const GroundPoint ofPointB = velocityAt(b, armB);
    const GroundPoint closing{ofPointB.x - ofPointA.x, ofPointB.z - ofPointA.z};
    const double into = dot(closing, normal);

    const double apart = js::min(kMostApart, 0.5 * depth + kClear);
    hit.shoves[0].move = times(normal, -apart);
    hit.shoves[1].move = times(normal, apart);
    if (into >= 0.0)
        return hit;
    hit.speed = -into;

    const double lightA = 1.0 / js::max(kLeastMass, a.mass);
    const double lightB = 1.0 / js::max(kLeastMass, b.mass);
    const double easyA = 1.0 / js::max(kLeastMass, a.yawInertia);
    const double easyB = 1.0 / js::max(kLeastMass, b.yawInertia);
    /// What a push of 1 along a direction changes there
    const auto give = [&](GroundPoint direction) {
        const double turnsA = turns(armA, direction);
        const double turnsB = turns(armB, direction);
        return lightA + lightB + turnsA * turnsA * easyA + turnsB * turnsB * easyB;
    };
    const double push = (-(1.0 + bounce) * into) / give(normal);

    // The bodies rub, no harder than it takes to stop them sliding
    GroundPoint slide{closing.x - into * normal.x, closing.z - into * normal.z};
    const double sliding = js::hypot(slide.x, slide.z);
    double rub = 0.0;
    if (sliding > 1e-4) {
        slide = {slide.x / sliding, slide.z / sliding};
        rub = js::max(-friction * push, js::min(friction * push, -sliding / give(slide)));
    }
    const GroundPoint impulse{push * normal.x + rub * slide.x, push * normal.z + rub * slide.z};
    hit.shoves[0].velocity = {-impulse.x * lightA, -impulse.z * lightA};
    hit.shoves[1].velocity = times(impulse, lightB);
    hit.shoves[0].turning = -turns(armA, impulse) * easyA;
    hit.shoves[1].turning = turns(armB, impulse) * easyB;
    return hit;
}

Shove heldBack(const Shove& shove, double speed) {
    const auto cut = [](GroundPoint by, double most) {
        const double size = js::hypot(by.x, by.z);
        return times(by, size > most ? most / size : 1.0);
    };
    // A graze turns no car by much: its tyres would hold it. A hit does, as far as it is off the middle
    const double turning = clamp(0.25 + 0.09 * speed, 0.25, 2.5);
    return {.move = cut(shove.move, 0.25),
            .velocity = cut(shove.velocity, js::max(6.0, 2.0 + 1.3 * speed)),
            .turning = clamp(shove.turning, -turning, turning)};
}

} // namespace lcd
