#include "sim/steering_torque.hpp"

#include <cmath>

namespace lcd {

namespace {

constexpr double kLeastHalfLength = 0.005;

/// Level at 0 and at 1
double eased(double x) {
    return x * x * (3.0 - 2.0 * x);
}

/// The trail of a brush tyre on a stiff carcass
double brushTrail(double slip) {
    if (slip <= 0.0)
        return 1.0;
    if (slip >= 1.0)
        return 0.0;
    const double sticking = 1.0 - slip;
    return (sticking * sticking * sticking) / (sticking + (slip * slip) / 3.0);
}

double help(const PowerSteering& steering, double driver) {
    const double x = (driver - steering.deadband) / js::max(1e-6, steering.ramp);
    if (x <= 0.0)
        return 0.0;
    return x >= 1.0 ? steering.most : steering.most * x * x * (3.0 - 2.0 * x);
}

Vector3 divided(const Vector3& v, double by) {
    return {v.x / by, v.y / by, v.z / by};
}

} // namespace

double patchHalfLength(double radius, double deflection) {
    const double d = js::min(js::max(0.0, deflection), radius);
    return std::sqrt(2.0 * radius * d - d * d);
}

double steeringTrail(double slip) {
    // With little slip it falls evenly, as the tyre's moment on the car does. Towards the limit it is the
    // brush tyre's, so that the wheel goes light before the tyre lets go.
    const double even = js::max(0.0, 1.0 - slip);
    return even * even + slip * brushTrail(slip);
}

double spinFrictionArm(double halfLength, double halfWidth) {
    const double a = js::max(kLeastHalfLength, halfLength);
    const double b = js::max(kLeastHalfLength, halfWidth);
    const double d = std::sqrt(a * a + b * b);
    return (2.0 * a * b * d + a * a * a * js::log((b + d) / a) + b * b * b * js::log((a + d) / b)) /
           (6.0 * a * b);
}

double twistStiffness(const TwistingPatch& patch) {
    const double a = js::max(kLeastHalfLength, patch.halfLength);
    const double b = patch.halfWidth;
    const double tread = (patch.corneringStiffness * (a * a + b * b)) / (3.0 * a);
    const double carcass = ((patch.corneringStiffness * a * a) / js::max(1e-3, patch.relaxationY) +
                            (patch.slipStiffness * b * b) / js::max(1e-3, patch.relaxationX)) /
                           3.0;
    return tread > 0.0 && carcass > 0.0 ? (tread * carcass) / (tread + carcass) : 0.0;
}

double stepTwist(double twist, double turn, double distance, double halfLength, double most) {
    const double next = (twist + turn) / (1.0 + distance / js::max(kLeastHalfLength, halfLength));
    return next > most ? most : next < -most ? -most : next;
}

double kingpinMoment(const KingpinLoads& in) {
    const auto inBody = [&](const Vector3& v) {
        return Vector3{dot(v, in.left), dot(v, in.up), dot(v, in.forward)};
    };
    const Vector3 normal = inBody(in.normal);
    const Vector3 forward = inBody(in.wheelForward);
    const Vector3 left = inBody(in.wheelLeft);
    const Vector3 force = forward * in.along + left * in.sideways + normal * in.load;

    // Its top leans inwards and backwards
    const double inwards = in.leftWheel ? -1.0 : 1.0;
    Vector3 kingpin{inwards * js::tan(in.inclination), 1.0, -js::tan(in.caster)};
    kingpin = divided(kingpin, length(kingpin));

    // The wheel's centre and axle from where the kingpin meets the ground, turned about it with the steering
    const double cosine = js::cos(in.steer);
    const double sine = js::sin(in.steer);
    const Vector3 centre = turned({-inwards * in.scrub, in.radius, -in.trail}, kingpin, cosine, sine);
    const Vector3 axle = turned({1.0, 0.0, 0.0}, kingpin, cosine, sine);

    // The wheel's lowest point. That it moves down or up with the steering is how the car's weight pulls.
    const Vector3 down = axle * dot(normal, axle) - normal;
    const double size = length(down);
    const Vector3 contact = centre + divided(down, size > 0.0 ? size : 1.0) * in.radius;

    return dot(cross(contact, force), kingpin) + in.aligning * dot(normal, kingpin) +
           in.tipping * dot(forward, kingpin);
}

double driversTorque(double torque, double speed, const PowerSteering& steering) {
    if (steering.most <= 0.0 || torque == 0.0)
        return torque;
    double left = 1.0;
    if (steering.fade) {
        const auto [from, to] = *steering.fade;
        left = 1.0 - eased(js::min(1.0, js::max(0.0, (std::abs(speed) - from) / js::max(1e-6, to - from))));
        if (left <= 0.0)
            return torque;
    }
    const double column = std::abs(torque) / steering.ratio;
    if (column <= steering.deadband)
        return torque;
    // The driver's torque and the help it brings must hold the column: more of one is more of the other
    double low = steering.deadband;
    double high = column;
    for (int i = 0; i < 24; i++) {
        const double middle = 0.5 * (low + high);
        if (middle * (1.0 + left * help(steering, middle)) > column)
            high = middle;
        else
            low = middle;
    }
    return js::sign(torque) * 0.5 * (low + high) * steering.ratio;
}

} // namespace lcd
