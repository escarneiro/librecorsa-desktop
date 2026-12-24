// The colours of dusk, night, clouds and rain against the web version's own table of them
// (tests/daylight_reference.json, from tools/daylight-reference.ts), with the shader's text read as C++
#include "render/colour_look.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>

namespace look_glsl {

struct vec3 {
    double x = 0, y = 0, z = 0;
    vec3() = default;
    vec3(double a, double b, double c) : x(a), y(b), z(c) {}
    explicit vec3(double all) : vec3(all, all, all) {}
};
vec3 operator+(const vec3& a, const vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
vec3 operator-(const vec3& a, const vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
vec3 operator*(const vec3& v, double by) {
    return {v.x * by, v.y * by, v.z * by};
}
double dot(const vec3& a, const vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
double smoothstep(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
vec3 clamp(const vec3& v, double least, double most) {
    return {std::clamp(v.x, least, most), std::clamp(v.y, least, most), std::clamp(v.z, least, most)};
}

// Its numbers are of float's size in the shader, of double's here
#ifdef __clang__
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define float double
#include "render/shaders/colour_look.glsl"
#undef float

} // namespace look_glsl

namespace {

look_glsl::ColourLook inShader(const lcd::ColourLook& look) {
    look_glsl::ColourLook out;
    out.shadows = {look.shadows[0], look.shadows[1], look.shadows[2]};
    out.warmth = look.warmth;
    out.highlights = {look.highlights[0], look.highlights[1], look.highlights[2]};
    out.tint = look.tint;
    out.saturation = look.saturation;
    out.lift = look.lift;
    return out;
}

} // namespace

TEST_CASE("dusk, night, clouds and rain colour the picture as the web's table does") {
    std::ifstream file(LCD_REPOSITORY "/native/tests/daylight_reference.json");
    const nlohmann::json looks = nlohmann::json::parse(file)["looks"];
    CHECK(looks.size() == 120);
    int changed = 0;
    for (const nlohmann::json& from : looks) {
        const auto [elevation, cloud, rain] = from["at"].get<std::array<double, 3>>();
        CAPTURE(elevation);
        CAPTURE(cloud);
        CAPTURE(rain);
        const lcd::ColourLook look = lcd::colourLook({elevation, 0.0, cloud, rain});
        // Where the web looks nothing up, at most a hundredth of a look is left
        const bool any = from["on"].get<bool>();
        changed += any;
        for (const nlohmann::json& texel : from["texels"]) {
            const auto [r, g, b, red, green, blue] = texel.get<std::array<double, 6>>();
            const look_glsl::vec3 colour = look_glsl::looked({r, g, b}, inShader(look));
            // Its texels are of 8 bits, for changes of half a unit; and it leaves out what is under a
            // hundredth
            const double near = 0.5 / 510.0 + 4 * 0.01 * 0.03;
            CHECK(std::abs(colour.x - r - red) <= near);
            CHECK(std::abs(colour.y - g - green) <= near);
            CHECK(std::abs(colour.z - b - blue) <= near);
        }
    }
    CHECK(changed > 60);
    // A clear day's picture is left as it is
    CHECK(lcd::colourLook({}) == lcd::ColourLook{});
    CHECK(lcd::colourLook({60.0, 10.0, 0.3, 0.05}) == lcd::ColourLook{});
}
