#pragma once

#include "core/exact_math.hpp"

#include <cmath>
#include <optional>

/// Upstream's `lc-math` value types (revision 10): a vector, quaternion and matrix by value, as the V4
/// kernels use them (`v4/math3d.hpp` is three.js's, which the car's body uses); sin, cos and hypot correctly
/// rounded
namespace lcd::v4::lcm {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    constexpr Vec3() = default;
    constexpr Vec3(double ax, double ay, double az) : x(ax), y(ay), z(az) {}

    double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double lengthSq() const { return dot(*this); }
    double length() const { return std::sqrt(lengthSq()); }
    std::optional<Vec3> tryNormalize() const {
        const double len = length();
        if (len > 0.0 && std::isfinite(len))
            return Vec3{x / len, y / len, z / len};
        return std::nullopt;
    }
    Vec3 normalizeOrZero() const { return tryNormalize().value_or(Vec3{}); }
    double distance(const Vec3& o) const { return Vec3{x - o.x, y - o.y, z - o.z}.length(); }

    friend Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend Vec3 operator-(const Vec3& a) { return {-a.x, -a.y, -a.z}; }
    friend Vec3 operator*(const Vec3& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
    friend Vec3 operator*(double s, const Vec3& a) { return {s * a.x, s * a.y, s * a.z}; }
    friend Vec3 operator/(const Vec3& a, double s) { return {a.x / s, a.y / s, a.z / s}; }
    Vec3& operator+=(const Vec3& o) { return *this = *this + o; }
    Vec3& operator-=(const Vec3& o) { return *this = *this - o; }
    Vec3& operator*=(double s) { return *this = *this * s; }
    bool operator==(const Vec3&) const = default;
};

constexpr Vec3 kZero{0.0, 0.0, 0.0};
constexpr Vec3 kX{1.0, 0.0, 0.0};
constexpr Vec3 kY{0.0, 1.0, 0.0};
constexpr Vec3 kZ{0.0, 0.0, 1.0};

struct Mat3;

struct Quat {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;

    static Quat fromAxisAngle(const Vec3& axis, double angle) {
        const double s = exact::sin(angle * 0.5);
        const double c = exact::cos(angle * 0.5);
        return {axis.x * s, axis.y * s, axis.z * s, c};
    }
    Vec3 xyz() const { return {x, y, z}; }
    Quat conjugate() const { return {-x, -y, -z, w}; }
    double normSq() const { return x * x + y * y + z * z + w * w; }
    Quat normalize() const {
        const double n = std::sqrt(normSq());
        if (n > 0.0 && std::isfinite(n))
            return {x / n, y / n, z / n, w / n};
        return {};
    }
    Vec3 rotate(const Vec3& v) const {
        const Vec3 q = xyz();
        const Vec3 t = q.cross(v) * 2.0;
        return v + t * w + q.cross(t);
    }
    friend Quat operator*(const Quat& a, const Quat& o) {
        return {a.w * o.x + a.x * o.w + a.y * o.z - a.z * o.y, a.w * o.y - a.x * o.z + a.y * o.w + a.z * o.x,
                a.w * o.z + a.x * o.y - a.y * o.x + a.z * o.w, a.w * o.w - a.x * o.x - a.y * o.y - a.z * o.z};
    }
    bool operator==(const Quat&) const = default;
};

struct Mat3 {
    double m[3][3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};

    Vec3 row(int i) const { return {m[i][0], m[i][1], m[i][2]}; }
    Vec3 mulVec(const Vec3& v) const { return {row(0).dot(v), row(1).dot(v), row(2).dot(v)}; }
    static Mat3 fromQuat(const Quat& q) {
        const double x = q.x, y = q.y, z = q.z, w = q.w;
        const double xx = x * x, yy = y * y, zz = z * z;
        const double xy = x * y, xz = x * z, yz = y * z;
        const double wx = w * x, wy = w * y, wz = w * z;
        return {{{1.0 - 2.0 * (yy + zz), 2.0 * (xy - wz), 2.0 * (xz + wy)},
                 {2.0 * (xy + wz), 1.0 - 2.0 * (xx + zz), 2.0 * (yz - wx)},
                 {2.0 * (xz - wy), 2.0 * (yz + wx), 1.0 - 2.0 * (xx + yy)}}};
    }
};

inline Vec3 rodriguesRotateSc(const Vec3& v, const Vec3& k, double sin, double cos) {
    return v * cos + k.cross(v) * sin + k * (k.dot(v) * (1.0 - cos));
}

struct Sphere3Pair {
    Vec3 pos;
    Vec3 neg;
};
constexpr double kSphere3TangentRelEps = 1e-12;
inline std::optional<Sphere3Pair> sphere3Intersect(const Vec3& c1, double r1, const Vec3& c2, double r2,
                                                   const Vec3& c3, double r3) {
    const Vec3 d12 = c2 - c1;
    const double d = d12.length();
    if (!(std::isfinite(d) && d > 0.0))
        return std::nullopt;
    const Vec3 ex = d12 / d;
    const Vec3 d13 = c3 - c1;
    const double i = ex.dot(d13);
    const auto eyOr = (d13 - ex * i).tryNormalize();
    if (!eyOr)
        return std::nullopt;
    const Vec3 ey = *eyOr;
    const Vec3 ez = ex.cross(ey);
    const double j = ey.dot(d13);
    if (j == 0.0 || !std::isfinite(j))
        return std::nullopt;
    const double r1Sq = r1 * r1;
    const double x = (r1Sq - r2 * r2 + d * d) / (2.0 * d);
    const double y = (r1Sq - r3 * r3 + i * i + j * j) / (2.0 * j) - (i / j) * x;
    double zSq = r1Sq - x * x - y * y;
    if (zSq < 0.0) {
        if (zSq >= -kSphere3TangentRelEps * r1Sq)
            zSq = 0.0;
        else
            return std::nullopt;
    }
    if (!std::isfinite(zSq))
        return std::nullopt;
    const double z = std::sqrt(zSq);
    const Vec3 base = c1 + ex * x + ey * y;
    return Sphere3Pair{base + ez * z, base - ez * z};
}

} // namespace lcd::v4::lcm
