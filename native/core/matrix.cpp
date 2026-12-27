#include "core/matrix.hpp"

#include <cmath>

namespace lcd {

Matrix placement(const Vector3& position, const Quaternion& turn, const Vector3& scale) {
    const auto [x, y, z, w] = turn;
    const double x2 = x + x, y2 = y + y, z2 = z + z;
    const double xx = x * x2, xy = x * y2, xz = x * z2;
    const double yy = y * y2, yz = y * z2, zz = z * z2;
    const double wx = w * x2, wy = w * y2, wz = w * z2;
    return {(1.0 - (yy + zz)) * scale.x,
            (xy + wz) * scale.x,
            (xz - wy) * scale.x,
            0.0, //
            (xy - wz) * scale.y,
            (1.0 - (xx + zz)) * scale.y,
            (yz + wx) * scale.y,
            0.0, //
            (xz + wy) * scale.z,
            (yz - wx) * scale.z,
            (1.0 - (xx + yy)) * scale.z,
            0.0, //
            position.x,
            position.y,
            position.z,
            1.0};
}

Quaternion rotationOf(const Matrix& m) {
    const double m11 = m[0], m21 = m[1], m31 = m[2];
    const double m12 = m[4], m22 = m[5], m32 = m[6];
    const double m13 = m[8], m23 = m[9], m33 = m[10];
    const double trace = m11 + m22 + m33;
    if (trace > 0.0) {
        const double s = 0.5 / std::sqrt(trace + 1.0);
        return {(m32 - m23) * s, (m13 - m31) * s, (m21 - m12) * s, 0.25 / s};
    }
    if (m11 > m22 && m11 > m33) {
        const double s = 2.0 * std::sqrt(1.0 + m11 - m22 - m33);
        return {0.25 * s, (m12 + m21) / s, (m13 + m31) / s, (m32 - m23) / s};
    }
    if (m22 > m33) {
        const double s = 2.0 * std::sqrt(1.0 + m22 - m11 - m33);
        return {(m12 + m21) / s, 0.25 * s, (m23 + m32) / s, (m13 - m31) / s};
    }
    const double s = 2.0 * std::sqrt(1.0 + m33 - m11 - m22);
    return {(m13 + m31) / s, (m23 + m32) / s, 0.25 * s, (m21 - m12) / s};
}

Placement takenApart(const Matrix& m) {
    const Vector3 position{m[12], m[13], m[14]};
    const double det = m[0] * (m[5] * m[10] - m[9] * m[6]) - m[4] * (m[1] * m[10] - m[9] * m[2]) +
                       m[8] * (m[1] * m[6] - m[5] * m[2]);
    if (det == 0.0)
        return {position, {}, {1.0, 1.0, 1.0}};
    const auto length = [&](std::size_t c) {
        return std::sqrt(m[c] * m[c] + m[c + 1] * m[c + 1] + m[c + 2] * m[c + 2]);
    };
    double sx = length(0);
    const double sy = length(4);
    const double sz = length(8);
    if (det < 0.0)
        sx = -sx;
    Matrix unscaled = m;
    for (std::size_t row = 0; row < 3; row++) {
        unscaled[row] *= 1.0 / sx;
        unscaled[4 + row] *= 1.0 / sy;
        unscaled[8 + row] *= 1.0 / sz;
    }
    return {position, rotationOf(unscaled), {sx, sy, sz}};
}

Matrix recomposed(const Matrix& m) {
    const Placement parts = takenApart(m);
    return placement(parts.position, parts.turn, parts.scale);
}

Matrix inverted(const Matrix& m) {
    const auto [n11, n21, n31, n41, n12, n22, n32, n42, n13, n23, n33, n43, n14, n24, n34, n44] = m;
    const double t1 = n11 * n22 - n21 * n12;
    const double t2 = n11 * n32 - n31 * n12;
    const double t3 = n11 * n42 - n41 * n12;
    const double t4 = n21 * n32 - n31 * n22;
    const double t5 = n21 * n42 - n41 * n22;
    const double t6 = n31 * n42 - n41 * n32;
    const double t7 = n13 * n24 - n23 * n14;
    const double t8 = n13 * n34 - n33 * n14;
    const double t9 = n13 * n44 - n43 * n14;
    const double t10 = n23 * n34 - n33 * n24;
    const double t11 = n23 * n44 - n43 * n24;
    const double t12 = n33 * n44 - n43 * n34;
    const double determinant = t1 * t12 - t2 * t11 + t3 * t10 + t4 * t9 - t5 * t8 + t6 * t7;
    if (determinant == 0.0)
        return {};
    const double scale = 1.0 / determinant;
    return {(n22 * t12 - n32 * t11 + n42 * t10) * scale, (n31 * t11 - n21 * t12 - n41 * t10) * scale,
            (n24 * t6 - n34 * t5 + n44 * t4) * scale,    (n33 * t5 - n23 * t6 - n43 * t4) * scale,
            (n32 * t9 - n12 * t12 - n42 * t8) * scale,   (n11 * t12 - n31 * t9 + n41 * t8) * scale,
            (n34 * t3 - n14 * t6 - n44 * t2) * scale,    (n13 * t6 - n33 * t3 + n43 * t2) * scale,
            (n12 * t11 - n22 * t9 + n42 * t7) * scale,   (n21 * t9 - n11 * t11 - n41 * t7) * scale,
            (n14 * t5 - n24 * t3 + n44 * t1) * scale,    (n23 * t3 - n13 * t5 - n43 * t1) * scale,
            (n22 * t8 - n12 * t10 - n32 * t7) * scale,   (n11 * t10 - n21 * t8 + n31 * t7) * scale,
            (n24 * t2 - n14 * t4 - n34 * t1) * scale,    (n13 * t4 - n23 * t2 + n33 * t1) * scale};
}

} // namespace lcd
