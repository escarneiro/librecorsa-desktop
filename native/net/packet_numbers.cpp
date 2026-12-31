#include "net/packet_numbers.hpp"

#include "core/jsmath.hpp"

#include <bit>
#include <cmath>
#include <limits>

// Ported from the web version's src/lib/net/state-codec.ts (toHalf, fromHalf, packQuat, unpackQuat)

namespace lcd::net {

namespace {

/// Math.SQRT1_2
constexpr double kHalfRoot = 0.7071067811865476;
constexpr double kTurnScale = 511.0 / kHalfRoot;

} // namespace

std::uint16_t toHalf(double value) {
    const auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(value));
    const std::uint32_t sign = (bits >> 16U) & 0x8000U;
    const std::uint32_t exponent = (bits >> 23U) & 0xffU;
    std::uint32_t digits = bits & 0x7fffffU;
    if (exponent == 0xffU)
        return static_cast<std::uint16_t>(sign | 0x7c00U | (digits != 0 ? 0x200U : 0U));
    const int e = static_cast<int>(exponent) - 127 + 15;
    if (e >= 0x1f)
        return static_cast<std::uint16_t>(sign | 0x7c00U);
    if (e <= 0) {
        if (e < -10)
            return static_cast<std::uint16_t>(sign);
        digits |= 0x800000U;
        const auto shift = static_cast<std::uint32_t>(14 - e);
        std::uint32_t half = digits >> shift;
        if (((digits >> (shift - 1U)) & 1U) != 0)
            half++;
        return static_cast<std::uint16_t>(sign | half);
    }
    std::uint32_t half = sign | (static_cast<std::uint32_t>(e) << 10U) | (digits >> 13U);
    // Rounded up into the exponent if need be
    if ((digits & 0x1000U) != 0)
        half++;
    return static_cast<std::uint16_t>(half);
}

double fromHalf(std::uint16_t half) {
    const double sign = (half & 0x8000U) != 0 ? -1.0 : 1.0;
    const int exponent = (half >> 10U) & 0x1f;
    const double digits = half & 0x3ffU;
    if (exponent == 0)
        return sign * digits * std::ldexp(1.0, -24);
    if (exponent == 0x1f)
        return digits != 0.0 ? std::numeric_limits<double>::quiet_NaN()
                             : sign * std::numeric_limits<double>::infinity();
    return sign * (1.0 + digits / 1024.0) * std::ldexp(1.0, exponent - 15);
}

std::uint32_t packTurn(const std::array<double, 4>& turn) {
    std::size_t largest = 0;
    for (std::size_t i = 1; i < 4; i++)
        if (std::abs(turn[i]) > std::abs(turn[largest]))
            largest = i;
    double length = js::hypot(turn[0], turn[1], turn[2], turn[3]);
    if (length == 0.0 || std::isnan(length))
        length = 1.0;
    // A turn and its opposite are the same: the largest part is made positive, so that it can be left out
    const double scale = turn[largest] < 0.0 ? -1.0 / length : 1.0 / length;
    auto bits = static_cast<std::uint32_t>(largest);
    for (std::size_t i = 0; i < 4; i++) {
        if (i == largest)
            continue;
        const double part = js::max(-511.0, js::min(511.0, js::round(turn[i] * scale * kTurnScale)));
        // (NaN is 0 there, as JavaScript's `|` has it)
        bits = (bits << 10U) | (std::isnan(part) ? 0U : static_cast<std::uint32_t>(part + 511.0));
    }
    return bits;
}

std::array<double, 4> unpackTurn(std::uint32_t bits) {
    std::array<double, 4> out{};
    const std::size_t largest = bits >> 30U;
    double sum = 0.0;
    std::uint32_t shift = 20;
    for (std::size_t i = 0; i < 4; i++) {
        if (i == largest)
            continue;
        const double part = (static_cast<double>((bits >> shift) & 0x3ffU) - 511.0) / kTurnScale;
        out[i] = part;
        sum += part * part;
        shift -= 10;
    }
    out[largest] = std::sqrt(js::max(0.0, 1.0 - sum));
    return out;
}

} // namespace lcd::net
