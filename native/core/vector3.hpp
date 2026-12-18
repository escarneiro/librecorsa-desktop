#pragma once

#include "core/jsmath.hpp"

#include <cmath>

/// Vectors, turns (quaternion.hpp) and matrices (matrix.hpp) in double precision. Each operation is done in
/// Three.js's order, so that the last bits agree with the web version: don't rearrange the sums.
namespace lcd {

struct Vector3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    friend bool operator==(const Vector3&, const Vector3&) = default;
};

inline Vector3 operator+(const Vector3& a, const Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vector3 operator-(const Vector3& a, const Vector3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vector3 operator*(const Vector3& v, double by) {
    return {v.x * by, v.y * by, v.z * by};
}

/// Not quite each part divided, which would round once less
inline Vector3 operator/(const Vector3& v, double by) {
    return v * (1.0 / by);
}

inline Vector3& operator+=(Vector3& a, const Vector3& b) {
    return a = a + b;
}

inline double dot(const Vector3& a, const Vector3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vector3 cross(const Vector3& a, const Vector3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline double lengthSquared(const Vector3& v) {
    return dot(v, v);
}

inline double length(const Vector3& v) {
    return std::sqrt(lengthSquared(v));
}

inline double distance(const Vector3& a, const Vector3& b) {
    return length(a - b);
}

/// A zero vector stays as it is, as does one with a NaN
inline Vector3 normalized(const Vector3& v) {
    const double size = length(v);
    return v / (size > 0.0 ? size : 1.0);
}

/// `v` turned about `axis`, one long, by the angle with this cosine and sine (Rodrigues). Not Three.js's: in
/// the order of the web version's suspension and steering.
inline Vector3 turned(const Vector3& v, const Vector3& axis, double cosine, double sine) {
    return v * cosine + cross(axis, v) * sine + axis * dot(axis, v) * (1.0 - cosine);
}

inline Vector3 lerp(const Vector3& a, const Vector3& b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

} // namespace lcd
