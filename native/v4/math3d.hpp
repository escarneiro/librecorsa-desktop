#pragma once

#include "core/exact_math.hpp"

#include <array>
#include <cmath>

/// `THREE.Vector3` and `THREE.Quaternion` as upstream's V4 car uses them (lc-sim's `vehicle/math3d.rs`): each
/// method computes in three's order, so the algebraic ones give three's bits; the trigonometry is exact
/// (CORE-MATH). The in-place methods return the value itself, to chain as three's do.
namespace lcd::v4 {

struct Quat;

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    static constexpr Vec3 fromArray(const std::array<double, 3>& a) { return {a[0], a[1], a[2]}; }
    constexpr std::array<double, 3> toArray() const { return {x, y, z}; }
    Vec3& set(double nx, double ny, double nz) {
        x = nx;
        y = ny;
        z = nz;
        return *this;
    }
    Vec3& copy(const Vec3& v) { return *this = v; }
    Vec3& add(const Vec3& v) {
        x += v.x;
        y += v.y;
        z += v.z;
        return *this;
    }
    Vec3& sub(const Vec3& v) {
        x -= v.x;
        y -= v.y;
        z -= v.z;
        return *this;
    }
    Vec3& subVectors(const Vec3& a, const Vec3& b) {
        x = a.x - b.x;
        y = a.y - b.y;
        z = a.z - b.z;
        return *this;
    }
    Vec3& addVectors(const Vec3& a, const Vec3& b) {
        x = a.x + b.x;
        y = a.y + b.y;
        z = a.z + b.z;
        return *this;
    }
    Vec3& addScaledVector(const Vec3& v, double s) {
        x += v.x * s;
        y += v.y * s;
        z += v.z * s;
        return *this;
    }
    Vec3& multiplyScalar(double s) {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }
    /// A multiply by the reciprocal, as three does
    Vec3& divideScalar(double s) { return multiplyScalar(1.0 / s); }
    double dot(const Vec3& v) const { return x * v.x + y * v.y + z * v.z; }
    double lengthSq() const { return x * x + y * y + z * z; }
    double length() const { return exact::sqrt(x * x + y * y + z * z); }
    /// Divided by its length, or by 1 when that is 0 or NaN
    Vec3& normalize() {
        const double l = length();
        return divideScalar(l == 0.0 || std::isnan(l) ? 1.0 : l);
    }
    Vec3& negate() {
        x = -x;
        y = -y;
        z = -z;
        return *this;
    }
    Vec3& cross(const Vec3& v) {
        const Vec3 a = *this;
        return crossVectors(a, v);
    }
    Vec3& crossVectors(const Vec3& a, const Vec3& b) {
        const double ax = a.x, ay = a.y, az = a.z;
        const double bx = b.x, by = b.y, bz = b.z;
        x = ay * bz - az * by;
        y = az * bx - ax * bz;
        z = ax * by - ay * bx;
        return *this;
    }
    Vec3& applyQuaternion(const Quat& q);
    Vec3 rotated(const Quat& q) const;
    bool operator==(const Vec3&) const = default;
};

enum class EulerOrder { Xyz, Yxz };

struct Quat {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;

    static constexpr Quat identity() { return {0.0, 0.0, 0.0, 1.0}; }
    Quat& set(double nx, double ny, double nz, double nw) {
        x = nx;
        y = ny;
        z = nz;
        w = nw;
        return *this;
    }
    Quat& setFromEuler(double ex, double ey, double ez, EulerOrder order) {
        const double c1 = exact::cos(ex / 2.0);
        const double c2 = exact::cos(ey / 2.0);
        const double c3 = exact::cos(ez / 2.0);
        const double s1 = exact::sin(ex / 2.0);
        const double s2 = exact::sin(ey / 2.0);
        const double s3 = exact::sin(ez / 2.0);
        if (order == EulerOrder::Xyz) {
            x = s1 * c2 * c3 + c1 * s2 * s3;
            y = c1 * s2 * c3 - s1 * c2 * s3;
            z = c1 * c2 * s3 + s1 * s2 * c3;
            w = c1 * c2 * c3 - s1 * s2 * s3;
        } else {
            x = s1 * c2 * c3 + c1 * s2 * s3;
            y = c1 * s2 * c3 - s1 * c2 * s3;
            z = c1 * c2 * s3 - s1 * s2 * c3;
            w = c1 * c2 * c3 + s1 * s2 * s3;
        }
        return *this;
    }
    Quat& setFromAxisAngle(const Vec3& axis, double angle) {
        const double half = angle / 2.0;
        const double s = exact::sin(half);
        x = axis.x * s;
        y = axis.y * s;
        z = axis.z * s;
        w = exact::cos(half);
        return *this;
    }
    Quat& conjugate() {
        x *= -1.0;
        y *= -1.0;
        z *= -1.0;
        return *this;
    }
    Quat& invert() { return conjugate(); }
    Quat inverted() const {
        Quat q = *this;
        q.conjugate();
        return q;
    }
    double dot(const Quat& v) const { return x * v.x + y * v.y + z * v.z + w * v.w; }
    double lengthSq() const { return x * x + y * y + z * z + w * w; }
    double length() const { return exact::sqrt(x * x + y * y + z * z + w * w); }
    Quat& normalize() {
        const double l = length();
        if (l == 0.0) {
            *this = identity();
        } else {
            const double r = 1.0 / l;
            x *= r;
            y *= r;
            z *= r;
            w *= r;
        }
        return *this;
    }
    /// this × q
    Quat& multiply(const Quat& q) {
        const Quat a = *this;
        return multiplyQuaternions(a, q);
    }
    /// q × this
    Quat& premultiply(const Quat& q) {
        const Quat b = *this;
        return multiplyQuaternions(q, b);
    }
    Quat& multiplyQuaternions(const Quat& a, const Quat& b) {
        const double qax = a.x, qay = a.y, qaz = a.z, qaw = a.w;
        const double qbx = b.x, qby = b.y, qbz = b.z, qbw = b.w;
        x = qax * qbw + qaw * qbx + qay * qbz - qaz * qby;
        y = qay * qbw + qaw * qby + qaz * qbx - qax * qbz;
        z = qaz * qbw + qaw * qbz + qax * qby - qay * qbx;
        w = qaw * qbw - qax * qbx - qay * qby - qaz * qbz;
        return *this;
    }
    /// The body's axes, as three's rotation matrix's columns
    std::array<Vec3, 3> basis() const {
        const double x2 = x + x, y2 = y + y, z2 = z + z;
        const double xx = x * x2, xy = x * y2, xz = x * z2;
        const double yy = y * y2, yz = y * z2, zz = z * z2;
        const double wx = w * x2, wy = w * y2, wz = w * z2;
        return {Vec3{1.0 - (yy + zz), xy + wz, xz - wy}, Vec3{xy - wz, 1.0 - (xx + zz), yz + wx},
                Vec3{xz + wy, yz - wx, 1.0 - (xx + yy)}};
    }
    bool operator==(const Quat&) const = default;
};

inline Vec3& Vec3::applyQuaternion(const Quat& q) {
    const double vx = x, vy = y, vz = z;
    const double qx = q.x, qy = q.y, qz = q.z, qw = q.w;
    const double tx = 2.0 * (qy * vz - qz * vy);
    const double ty = 2.0 * (qz * vx - qx * vz);
    const double tz = 2.0 * (qx * vy - qy * vx);
    x = vx + qw * tx + qy * tz - qz * ty;
    y = vy + qw * ty + qz * tx - qx * tz;
    z = vz + qw * tz + qx * ty - qy * tx;
    return *this;
}

inline Vec3 Vec3::rotated(const Quat& q) const {
    Vec3 v = *this;
    v.applyQuaternion(q);
    return v;
}

} // namespace lcd::v4
