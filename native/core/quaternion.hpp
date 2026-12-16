#pragma once

#include "core/vector3.hpp"

namespace lcd {

/// A turn, of length 1. In Three.js's order of operations, as Vector3.
struct Quaternion {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;

    friend bool operator==(const Quaternion&, const Quaternion&) = default;
};

inline Vector3 rotated(const Vector3& v, const Quaternion& q) {
    const double tx = 2.0 * (q.y * v.z - q.z * v.y);
    const double ty = 2.0 * (q.z * v.x - q.x * v.z);
    const double tz = 2.0 * (q.x * v.y - q.y * v.x);
    return {v.x + q.w * tx + q.y * tz - q.z * ty, v.y + q.w * ty + q.z * tx - q.x * tz,
            v.z + q.w * tz + q.x * ty - q.y * tx};
}

/// Between two turns that are close to each other, such as a car's from one moment to the next
inline Quaternion between(const Quaternion& a, const Quaternion& b, double t) {
    // q and -q are the same turn: the nearer one
    const double side = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0 ? -1.0 : 1.0;
    const auto mix = [&](double from, double to) { return from + (side * to - from) * t; };
    const Quaternion q{mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z), mix(a.w, b.w)};
    const double size = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / size, q.y / size, q.z / size, q.w / size};
}

} // namespace lcd
