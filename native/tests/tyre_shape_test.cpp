#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>

// The shader's own text, read as C++: with these for GLSL's words, and in double precision, so that it can be
// compared closely
namespace glsl {

using std::abs, std::acos, std::cos, std::exp, std::log, std::max, std::min, std::sin, std::sqrt;

struct vec2 {
    double x, y;
    vec2(double a, double b) : x(a), y(b) {}
};
struct vec3 {
    double x = 0, y = 0, z = 0;
    vec3() = default;
    vec3(double a, double b, double c) : x(a), y(b), z(c) {}
};
struct vec4 {
    double x = 0, y = 0, z = 0, w = 0;
};
vec3 operator+(const vec3& a, const vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
vec3 operator*(const vec3& v, double by) {
    return {v.x * by, v.y * by, v.z * by};
}
double dot(const vec3& a, const vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
double length(const vec2& v) {
    return std::hypot(v.x, v.y);
}
double inversesqrt(double x) {
    return 1.0 / std::sqrt(x);
}
double clamp(double x, double low, double high) {
    return std::min(std::max(x, low), high);
}
vec3 mix(const vec3& a, const vec3& b, double t) {
    return a * (1.0 - t) + b * t;
}

#ifdef __clang__
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define float double
#include "render/shaders/tyre_shape.glsl"
#undef float

} // namespace glsl

namespace {

using Json = nlohmann::json;

glsl::vec4 four(const Json& j) {
    return {j[0], j[1], j[2], j[3]};
}

TEST_CASE("the shader moves a tyre's vertices as the web version's does") {
    std::ifstream file(LCD_REPOSITORY "/native/tests/tyre_seating_reference.json");
    REQUIRE(file);
    double farthest = 0.0;
    std::size_t compared = 0;
    std::size_t moved = 0;
    for (const Json& car : Json::parse(file))
        for (const Json& picture : car["pictures"])
            for (const Json& drawn : picture["drawn"]) {
                const Json& across = drawn["across"];
                const Json& along = drawn["along"];
                const glsl::TyreShape shape{four(drawn["turn"]), four(drawn["section"]), four(drawn["lean"]),
                                            four(drawn["road"]), four(across[0]),        four(across[1]),
                                            four(across[2]),     four(along[0]),         four(along[1]),
                                            four(along[2])};
                for (const Json& v : drawn["vertices"]) {
                    const auto out = glsl::shapedTyre(shape, {v[0], v[1], v[2]}, {v[3], v[4], v[5]});
                    const std::array ours{out.place.x,  out.place.y,  out.place.z,
                                          out.normal.x, out.normal.y, out.normal.z};
                    for (std::size_t i = 0; i < ours.size(); i++)
                        farthest = std::max(farthest, std::abs(ours[i] - v[6 + i].get<double>()));
                    compared++;
                    moved += std::hypot(ours[0] - v[0].get<double>(), ours[1] - v[1].get<double>(),
                                        ours[2] - v[2].get<double>()) > 0.004
                                 ? 1U
                                 : 0U;
                }
            }
    CHECK(compared == 4000);
    CHECK(moved > 500);
    CHECK(farthest < 1e-7);
}

} // namespace
