#pragma once

#include "core/jsmath.hpp"
#include "core/vector3.hpp"

namespace lcd {

/// A turn, when its length is 1. In Three.js's order of operations, as Vector3.
struct Quaternion {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;

    friend bool operator==(const Quaternion&, const Quaternion&) = default;
};

/// @param axis has length 1
/// @param angle in radians, clockwise when looking along the axis
inline Quaternion aroundAxis(const Vector3& axis, double angle) {
    const double half = angle / 2.0;
    const double sine = js::sin(half);
    return {axis.x * sine, axis.y * sine, axis.z * sine, js::cos(half)};
}

/// Around z first, then x, then y: for a car, its roll, pitch and heading (Three.js's order "YXZ")
inline Quaternion fromAngles(double x, double y, double z) {
    const double c1 = js::cos(x / 2.0), c2 = js::cos(y / 2.0), c3 = js::cos(z / 2.0);
    const double s1 = js::sin(x / 2.0), s2 = js::sin(y / 2.0), s3 = js::sin(z / 2.0);
    return {s1 * c2 * c3 + c1 * s2 * s3, c1 * s2 * c3 - s1 * c2 * s3, c1 * c2 * s3 - s1 * s2 * c3,
            c1 * c2 * c3 + s1 * s2 * s3};
}

/// First `b`, then `a`
inline Quaternion operator*(const Quaternion& a, const Quaternion& b) {
    return {a.x * b.w + a.w * b.x + a.y * b.z - a.z * b.y, a.y * b.w + a.w * b.y + a.z * b.x - a.x * b.z,
            a.z * b.w + a.w * b.z + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

/// The turn back, for one of length 1
inline Quaternion inverted(const Quaternion& q) {
    return {-q.x, -q.y, -q.z, q.w};
}

inline double length(const Quaternion& q) {
    return std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
}

/// One of length 0 becomes no turn at all
inline Quaternion normalized(const Quaternion& q) {
    const double size = length(q);
    if (size == 0.0)
        return {};
    const double scale = 1.0 / size;
    return {q.x * scale, q.y * scale, q.z * scale, q.w * scale};
}

inline Vector3 rotated(const Vector3& v, const Quaternion& q) {
    const double tx = 2.0 * (q.y * v.z - q.z * v.y);
    const double ty = 2.0 * (q.z * v.x - q.x * v.z);
    const double tz = 2.0 * (q.x * v.y - q.y * v.x);
    return {v.x + q.w * tx + q.y * tz - q.z * ty, v.y + q.w * ty + q.z * tx - q.x * tz,
            v.z + q.w * tz + q.x * ty - q.y * tx};
}

/// Between two turns that are close to each other, such as a car's from one moment to the next. Our own:
/// Three.js has only the exact and slower slerp.
inline Quaternion between(const Quaternion& a, const Quaternion& b, double t) {
    // q and -q are the same turn: the nearer one
    const double side = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0 ? -1.0 : 1.0;
    const auto mix = [&](double from, double to) { return from + (side * to - from) * t; };
    return normalized(Quaternion{mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z), mix(a.w, b.w)});
}

/// `f` of the way from `a` to `b`, as the web version has it for recorded cars (`nlerpQuat`)
inline Quaternion mixed(const Quaternion& a, Quaternion b, double f) {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0)
        b = {-b.x, -b.y, -b.z, -b.w};
    const double x = a.x + (b.x - a.x) * f;
    const double y = a.y + (b.y - a.y) * f;
    const double z = a.z + (b.z - a.z) * f;
    const double w = a.w + (b.w - a.w) * f;
    const double length = js::hypot(x, y, z, w);
    if (!(length > 1e-12))
        return a;
    return {x / length, y / length, z / length, w / length};
}

} // namespace lcd
