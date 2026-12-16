#pragma once

#include "core/jsmath.hpp"

#include <cmath>

/// Vectors in double precision, with each operation done in Three.js's order, so that the last bits agree
/// with the web version. Step 3.1 of the plan adds the rest of its maths.
namespace lcd {

struct Vector3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    friend bool operator==(const Vector3&, const Vector3&) = default;
};

inline Vector3 operator-(const Vector3& a, const Vector3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vector3 operator+(const Vector3& a, const Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vector3 operator*(const Vector3& v, double by) {
    return {v.x * by, v.y * by, v.z * by};
}

inline double length(const Vector3& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

inline double distance(const Vector3& a, const Vector3& b) {
    return length(a - b);
}

inline double dot(const Vector3& a, const Vector3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

/// A zero vector stays zero
inline Vector3 normalized(const Vector3& v) {
    const double size = length(v);
    const double scale = 1.0 / (size == 0.0 ? 1.0 : size);
    return {v.x * scale, v.y * scale, v.z * scale};
}

inline Vector3 cross(const Vector3& a, const Vector3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline Vector3 lerp(const Vector3& a, const Vector3& b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

/// `v` turned by `angle` (rad) around `axis`, which has length 1
inline Vector3 rotated(const Vector3& v, const Vector3& axis, double angle) {
    const double half = angle / 2.0;
    const double sine = js::sin(half);
    const double qx = axis.x * sine, qy = axis.y * sine, qz = axis.z * sine, qw = js::cos(half);
    const double tx = 2.0 * (qy * v.z - qz * v.y);
    const double ty = 2.0 * (qz * v.x - qx * v.z);
    const double tz = 2.0 * (qx * v.y - qy * v.x);
    return {v.x + qw * tx + qy * tz - qz * ty, v.y + qw * ty + qz * tx - qx * tz,
            v.z + qw * tz + qx * ty - qy * tx};
}

} // namespace lcd
