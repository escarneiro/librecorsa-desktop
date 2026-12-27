#pragma once

#include "render/camera.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace lcd {

// Where a model's parts come to be, and whether a picture shows any of them

inline Vec3 transform(const Mat4& m, const Vec3& p) {
    Vec3 out{};
    for (std::size_t row = 0; row < 3; row++)
        out[row] = m[row] * p[0] + m[4 + row] * p[1] + m[8 + row] * p[2] + m[12 + row];
    return out;
}

/// First `b`, then `a`
inline Mat4 multiplied(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (std::size_t column = 0; column < 16; column += 4)
        for (std::size_t row = 0; row < 4; row++)
            for (std::size_t i = 0; i < 4; i++)
                out[column + row] += a[4 * i + row] * b[column + i];
    return out;
}

/// The most that it makes anything longer, at least
inline float stretch(const Mat4& m) {
    float most = 0.0F;
    for (std::size_t axis = 0; axis < 12; axis += 4)
        most = std::max(most, m[axis] * m[axis] + m[axis + 1] * m[axis + 1] + m[axis + 2] * m[axis + 2]);
    return std::sqrt(most);
}

/// Whether some of a ball may be in the map: it is as wide as clip space, and nothing past its floor is
/// wanted
inline bool reaches(const Mat4& map, const Vec3& centre, float radius) {
    for (std::size_t axis = 0; axis < 3; axis++) {
        const float at =
            map[axis] * centre[0] + map[4 + axis] * centre[1] + map[8 + axis] * centre[2] + map[12 + axis];
        const float off = radius * std::hypot(map[axis], map[4 + axis], map[8 + axis]);
        if (at + off < (axis == 2 ? 0.0F : -1.0F) || at - off > 1.0F)
            return false;
    }
    return true;
}

/// Whether some of a ball may be in a picture
/// @param map from the world to clip space
inline bool inPicture(const Mat4& map, const Vec3& centre, float radius) {
    // How far inside it is of a plane that two rows add up to
    const auto outside = [&](std::size_t axis, float sign) {
        std::array<float, 4> plane{};
        for (std::size_t i = 0; i < 4; i++)
            plane[i] = (axis == 2 ? 0.0F : map[4 * i + 3]) + sign * map[4 * i + axis];
        return plane[0] * centre[0] + plane[1] * centre[1] + plane[2] * centre[2] + plane[3] <
               -radius * std::hypot(plane[0], plane[1], plane[2]);
    };
    return !outside(0, 1.0F) && !outside(0, -1.0F) && !outside(1, 1.0F) && !outside(1, -1.0F) &&
           !outside(2, 1.0F);
}

/// Whether a camera shows the world as a mirror does
inline bool isTurned(const Camera::Axes& axes) {
    const auto& [r, u, b] = axes;
    return (r[1] * u[2] - r[2] * u[1]) * b[0] + (r[2] * u[0] - r[0] * u[2]) * b[1] +
               (r[0] * u[1] - r[1] * u[0]) * b[2] <
           0.0F;
}

} // namespace lcd
