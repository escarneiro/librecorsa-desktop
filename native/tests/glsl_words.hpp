#pragma once

// Shaders' text can be read as C++, with these for GLSL's words, and in double precision: include it in a
// namespace that uses this one, with `#define float double`

#include "render/vulkan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>

namespace glsl {
using std::abs, std::cos, std::exp, std::floor, std::log2, std::max, std::min, std::pow, std::sin, std::sqrt;

struct vec2 {
    double x = 0, y = 0;
    vec2(double a, double b) : x(a), y(b) {}
};
struct vec3 {
    double r = 0, g = 0, b = 0;
    double x = 0, y = 0, z = 0;
    vec3() = default;
    vec3(double a, double b_, double c) : r(a), g(b_), b(c), x(a), y(b_), z(c) {}
    explicit vec3(double all) : vec3(all, all, all) {}
};
struct vec4 {
    vec3 rgb, xyz;
    double r = 0, g = 0, b = 0, a = 0;
    double x = 0, y = 0, z = 0, w = 0;
    vec4() = default;
    vec4(const vec3& v, double d)
        : rgb(v), xyz(v), r(v.x), g(v.y), b(v.z), a(d), x(v.x), y(v.y), z(v.z), w(d) {}
    vec4(double x_, double y_, double z_, double w_) : vec4(vec3(x_, y_, z_), w_) {}
};
template <class F> vec3 each(const vec3& a, const vec3& b, F f) {
    return {f(a.x, b.x), f(a.y, b.y), f(a.z, b.z)};
}
inline vec3 operator+(const vec3& a, const vec3& b) {
    return each(a, b, std::plus<>());
}
inline vec3 operator-(const vec3& a, const vec3& b) {
    return each(a, b, std::minus<>());
}
inline vec3 operator*(const vec3& a, const vec3& b) {
    return each(a, b, std::multiplies<>());
}
inline vec3 operator/(const vec3& a, const vec3& b) {
    return each(a, b, std::divides<>());
}
inline vec3 operator*(const vec3& v, double by) {
    return v * vec3(by);
}
inline vec4 operator+(const vec4& a, const vec4& b) {
    return {a.rgb + b.rgb, a.a + b.a};
}
inline vec4 operator*(const vec4& a, double by) {
    return {a.rgb * by, a.a * by};
}
inline vec3 min(const vec3& a, const vec3& b) {
    return each(a, b, [](double x, double y) { return std::min(x, y); });
}
inline vec3 max(const vec3& a, const vec3& b) {
    return each(a, b, [](double x, double y) { return std::max(x, y); });
}
inline vec3& operator+=(vec3& a, const vec3& b) {
    return a = a + b;
}
inline double dot(const vec3& a, const vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline vec3 normalize(const vec3& v) {
    return v * (1.0 / std::sqrt(dot(v, v)));
}
inline double clamp(double x, double low, double high) {
    return std::clamp(x, low, high);
}
inline vec3 clamp(const vec3& v, double low, double high) {
    return {clamp(v.x, low, high), clamp(v.y, low, high), clamp(v.z, low, high)};
}
template <class T> T mix(const T& a, const T& b, double t) {
    return a * (1.0 - t) + b * t;
}
inline double smoothstep(double from, double to, double x) {
    const double t = clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
inline double mod(double x, double by) {
    return x - by * std::floor(x / by);
}

inline float half(std::uint16_t h) {
    const int power = h >> 10;
    const float part = static_cast<float>(h & 1023) / 1024.0F;
    return power == 0 ? std::ldexp(part, -14) : std::ldexp(1.0F + part, power - 15);
}

/// As a sampler reads it: between its texels too, and past its edges what is at them
inline vec4 sampled(std::span<const std::byte> table, VkExtent3D size, double u, double v, double w) {
    struct Along {
        std::array<std::uint32_t, 2> texels;
        double between;
    };
    const auto along = [](double at, std::uint32_t texels) {
        const double place = std::clamp(at * texels - 0.5, 0.0, texels - 1.0);
        const auto first = static_cast<std::uint32_t>(place);
        return Along{{first, std::min(first + 1, texels - 1)}, place - first};
    };
    const std::array ways{along(u, size.width), along(v, size.height), along(w, size.depth)};
    vec4 out;
    for (std::uint32_t corner = 0; corner < 8; corner++) {
        double weight = 1.0;
        std::array<std::uint32_t, 3> at{};
        for (std::uint32_t i = 0; i < 3; i++) {
            const std::uint32_t side = corner >> i & 1U;
            at[i] = ways[i].texels[side];
            weight *= side == 1 ? ways[i].between : 1.0 - ways[i].between;
        }
        std::array<std::uint16_t, 4> texel{};
        std::memcpy(
            texel.data(),
            &table[std::size_t{8} * (at[0] + std::size_t{size.width} * (at[1] + size.height * at[2]))],
            sizeof texel);
        out = out + vec4(vec3(half(texel[0]), half(texel[1]), half(texel[2])), half(texel[3])) * weight;
    }
    return out;
}

} // namespace glsl
