#pragma once

#include "core/quaternion.hpp"

#include <array>
#include <cstddef>

namespace lcd {

/// Column by column, as glTF, Three.js and Vulkan's shaders have them. The last column is the position.
/// In Three.js's order of operations, as Vector3.
using Matrix = std::array<double, 16>;

/// First `b`, then `a`
inline Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (std::size_t column = 0; column < 16; column += 4)
        for (std::size_t row = 0; row < 4; row++)
            out[column + row] = a[row] * b[column] + a[4 + row] * b[column + 1] + a[8 + row] * b[column + 2] +
                                a[12 + row] * b[column + 3];
    return out;
}

/// From a thing's space to that of what it is in: scaled, then turned, then moved
Matrix placement(const Vector3& position, const Quaternion& turn, const Vector3& scale = {1.0, 1.0, 1.0});

/// What `placement` puts together
struct Placement {
    Vector3 position;
    Quaternion turn;
    Vector3 scale{1.0, 1.0, 1.0};
};
/// The way back, as Three.js's `Matrix4.decompose`
Placement takenApart(const Matrix& m);

/// Taken apart into a place, a turn and a scale, and put together again, as Three.js's `Matrix4.decompose` and
/// `compose` do with a glTF node's matrix
Matrix recomposed(const Matrix& m);

/// All zeros when there is no way back
Matrix inverted(const Matrix& m);

inline Vector3 transformed(const Vector3& p, const Matrix& m) {
    const double w = 1.0 / (m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15]);
    return {(m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12]) * w,
            (m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13]) * w,
            (m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]) * w};
}

/// Of one that scales nothing, as Three.js's `Quaternion.setFromRotationMatrix`
Quaternion rotationOf(const Matrix& m);

/// Where the x (0), y (1) or z (2) axis goes, or the position (3)
inline Vector3 column(const Matrix& m, std::size_t index) {
    return {m[4 * index], m[4 * index + 1], m[4 * index + 2]};
}

} // namespace lcd
