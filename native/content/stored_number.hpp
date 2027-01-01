#pragma once

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace lcd {

/// A number a model stores, as Three.js reads it (`getX`, `getComponent`): one kept as a whole number for a fraction
/// (glTF's `normalized`) is scaled back in doubles, which our 32-bit copy of it stands for exactly. `type` is glTF's
/// componentType (5126 for 32-bit numbers)
inline double storedValue(float value, std::uint32_t type, bool normalized) {
    if (type == 5126 || !normalized)
        return value;
    const bool signedType = type == 5120 || type == 5122;
    const double scale = type == 5120 ? 127.0 : type == 5121 ? 255.0 : type == 5122 ? 32767.0 : 65535.0;
    const double whole = std::round(static_cast<double>(value) * scale) + 0.0; // as stored: no -0
    return signedType ? js::max(whole / scale, -1.0) : whole / scale;
}

/// A share of 1 in 16 bits (VertexColour); what lies outside is brought in
inline std::uint16_t storedShare(double value) {
    return static_cast<std::uint16_t>(std::lround(std::clamp(value, 0.0, 1.0) * 65535.0));
}

/// A number written into stored values as Three.js writes it (`setXYZ`): rounded to a whole number when the file keeps
/// fractions so (`normalized`), then wrapped into the integer type as a typed array wraps it; given back as read
inline float storedWrite(double value, std::uint32_t type, bool normalized) {
    if (type == 5126)
        return static_cast<float>(value);
    const bool signedType = type == 5120 || type == 5122;
    const int bits = type == 5120 || type == 5121 ? 8 : 16;
    const double scale = bits == 8 ? (signedType ? 127.0 : 255.0) : (signedType ? 32767.0 : 65535.0);
    double whole = normalized ? js::round(value * scale) : value;
    // ToInt16 and its kin: not a finite number is 0; the rest truncated and taken modulo 2^bits
    whole = std::isfinite(whole) ? std::trunc(whole) : 0.0;
    const double span = std::ldexp(1.0, bits);
    whole = std::fmod(whole, span);
    if (whole < 0.0)
        whole += span;
    if (signedType && whole >= span / 2.0)
        whole -= span;
    whole += 0.0; // a whole number keeps no sign: -0 is stored as 0
    if (!normalized)
        return static_cast<float>(whole);
    return static_cast<float>(signedType ? js::max(whole / scale, -1.0) : whole / scale);
}

} // namespace lcd
