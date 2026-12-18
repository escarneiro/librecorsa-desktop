#include "core/matrix.hpp"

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
