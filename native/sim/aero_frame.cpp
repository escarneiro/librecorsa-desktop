#include "sim/aero_frame.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

constexpr Vector3 kUp{0.0, 1.0, 0.0};
/// Of a wing's force that comes at once
constexpr double kAtOnce = 0.22;

double longAs(const Vector3& v) {
    return js::hypot(v.x, v.y, v.z);
}

Vector3 divided(const Vector3& v, double by) {
    return {v.x / by, v.y / by, v.z / by};
}

Vector3 axleNormal(const WheelGround& left, const WheelGround& right) {
    if (left.grounded && right.grounded) {
        const Vector3 sum = left.normal + right.normal;
        const double size = longAs(sum);
        return size > 1e-6 ? divided(sum, size) : kUp;
    }
    return left.grounded ? left.normal : right.grounded ? right.normal : kUp;
}

} // namespace

AxleClearance axleClearance(const Vector3& point, const WheelGround& left, const WheelGround& right) {
    const Vector3 normal = axleNormal(left, right);
    const double height = 0.5 * (left.height + right.height);
    if (normal == kUp)
        return {point.y - height, normal};
    const Vector3 middle{0.5 * (left.mount.x + right.mount.x), height, 0.5 * (left.mount.z + right.mount.z)};
    return {dot(point - middle, normal), normal};
}

double roadRoll(const Vector3& bodyLeft, const Vector3& front, const Vector3& rear) {
    const Vector3 sum = front + rear;
    const double size = longAs(sum);
    if ((sum.x == 0.0 && sum.z == 0.0) || !(size > 1e-6))
        return js::asin(std::clamp(bodyLeft.y, -1.0, 1.0));
    return js::asin(std::clamp(dot(bodyLeft, divided(sum, size)), -1.0, 1.0));
}

double rollDownforce(double roll) {
    const double r = js::min(0.12, std::abs(roll));
    return js::max(0.86, 1.0 - 1.8 * r * r);
}

double strutScale(const WheelGround& ground, const Vector3& bodyUp) {
    if (!ground.grounded || ground.normal == kUp)
        return 1.0 / js::max(0.3, bodyUp.y);
    return ground.normal.y / js::max(0.3, dot(bodyUp, ground.normal));
}

SideAir sideAir(const SideAirData& data) {
    const double drag = data.mapDrag ? *data.mapDrag : data.bodyDrag > 0.0 ? data.bodyDrag : 0.85;
    // A wing, and a floor with it, put the push further back, which keeps the car's nose into the wind
    const double back = data.rearWing && data.floor ? -0.15 : data.rearWing ? -0.11 : -0.06;
    return {.area = data.area ? js::max(0.0, *data.area)
                              : std::clamp(0.75 * data.wheelbase + 0.45 * drag, 1.8, 3.6),
            .forwards = data.forwards.value_or(back * data.wheelbase),
            .up = data.dragHeight ? js::min(0.25, js::max(-0.1, *data.dragHeight * 0.5)) : 0.0};
}

double sidePush(const SideAir& side, const AirFlow& flow) {
    if (side.area <= 0.0)
        return 0.0;
    const double ahead = dot(flow.speed, flow.forward);
    const double sideways = dot(flow.speed, flow.left) + dot(flow.turning, flow.up) * side.forwards;
    const double squared = ahead * ahead + sideways * sideways;
    if (squared < 1.0)
        return 0.0;
    const double slip = sideways / std::sqrt(squared);
    const double pressure = 0.5 * flow.density * squared;
    return -pressure * side.area * slip;
}

double airLagShare(double step, double wheelbase, double speed) {
    if (!(step > 0.0))
        return 0.0;
    const double lag = js::min(0.035, (0.20 * wheelbase) / js::max(20.0, speed));
    return lag > 1e-6 ? 1.0 - js::exp(-step / lag) : 1.0;
}

double wingResponse(double wanted, double lagged) {
    return wanted == lagged ? wanted : kAtOnce * wanted + (1.0 - kAtOnce) * lagged;
}

} // namespace lcd
