// How what the mirrors show is drawn and looked up: the pace against the web version's
// (tests/mirrors_reference.json, from tools/mirrors-reference.ts), the cameras, and the shaders' own maths
#include "render/mirror_clock.hpp"
#include "render/mirror_strip.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>

// The shader's text, read as C++: with these for GLSL's words, and in double precision
namespace glsl {

using std::abs, std::max, std::min;

struct vec2 {
    double x = 0, y = 0;
    vec2(double a, double b) : x(a), y(b) {}
};
struct vec3 {
    double x = 0, y = 0, z = 0;
    vec2 xy{0, 0};
    vec3(double a, double b, double c) : x(a), y(b), z(c), xy(a, b) {}
    explicit vec3(double all) : vec3(all, all, all) {}
};
struct vec4 {
    double w = 0;
    vec3 xyz;
    vec2 xy, zw;
    vec4(double a, double b, double c, double d) : w(d), xyz(a, b, c), xy(a, b), zw(c, d) {}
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
vec2 operator-(const vec2& a, const vec2& b) {
    return {a.x - b.x, a.y - b.y};
}
vec2 operator+(const vec2& a, double b) {
    return {a.x + b, a.y + b};
}
vec2 operator/(const vec2& a, double b) {
    return {a.x / b, a.y / b};
}
vec2 operator/(const vec2& a, const vec2& b) {
    return {a.x / b.x, a.y / b.y};
}
double dot(const vec3& a, const vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
double length(const vec2& v) {
    return std::hypot(v.x, v.y);
}
vec3 normalize(const vec3& v) {
    return v * (1.0 / std::sqrt(dot(v, v)));
}
vec2 abs(const vec2& v) {
    return {std::abs(v.x), std::abs(v.y)};
}
vec2 max(const vec2& v, double least) {
    return {std::max(v.x, least), std::max(v.y, least)};
}
double clamp(double x, double low, double high) {
    return std::min(std::max(x, low), high);
}
vec2 clamp(const vec2& v, double low, double high) {
    return {clamp(v.x, low, high), clamp(v.y, low, high)};
}
vec3 mix(const vec3& a, const vec3& b, double t) {
    return a * (1.0 - t) + b * t;
}
double smoothstep(double from, double to, double x) {
    const double t = clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

#ifdef __clang__
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define float double
#include "render/shaders/mirror.glsl"
#undef float

} // namespace glsl

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/mirrors_reference.json");
        REQUIRE(file);
        return Json::parse(file);
    }();
    return all;
}

/// Where a place is in a picture: from -1 to 1 rightwards and downwards
std::array<float, 2> inPicture(const RearCamera& from, const Vec3& at) {
    const Mat4 m = from.camera.viewProjection(from.aspect);
    std::array<float, 4> clip{};
    for (std::size_t row = 0; row < 4; row++)
        clip[row] = m[row] * at[0] + m[4 + row] * at[1] + m[8 + row] * at[2] + m[12 + row];
    REQUIRE(clip[3] > 0.0F);
    return {clip[0] / clip[3], clip[1] / clip[3]};
}

TEST_CASE("the mirrors are drawn as often as in the web version") {
    std::size_t frames = 0;
    for (const Json& drive : reference().at("clocks")) {
        MirrorClock clock;
        for (const Json& frame : drive) {
            REQUIRE(clock.next(frame[0].get<double>()) == (frame[1].get<int>() == 1));
            frames++;
        }
    }
    CHECK(frames == 4800);
}

TEST_CASE("the glass looks up the picture where the web version does") {
    std::size_t compared = 0;
    for (const Json& car : reference().at("cars")) {
        const Json &eye = car["eye"], &view = car["view"], &camera = view["camera"];
        const double left = view["left"], right = view["right"], bottom = view["bottom"], top = view["top"];
        for (const Json& look : car["looks"]) {
            if (look["at"].is_null())
                continue;
            const Json &p = look["p"], &n = look["n"];
            const glsl::vec2 got =
                glsl::seenInMirror({p[0], p[1], p[2]}, {n[0], n[1], n[2]}, {eye[0], eye[1], eye[2], 12.0},
                                   {camera[0], camera[1], camera[2]}, {left, bottom, right, top});
            // Of a picture's rows the first is the top one
            CHECK(std::abs(got.x - (look["at"][0].get<double>() - left) / (right - left)) < 1e-4);
            CHECK(std::abs(got.y - (top - look["at"][1].get<double>()) / (top - bottom)) < 1e-4);
            compared++;
        }
    }
    CHECK(compared >= 100);
}

TEST_CASE("a camera through a window shows just that") {
    const Camera::Axes axes{{0.0F, 0.0F, -1.0F}, {0.0F, 1.0F, 0.0F}, {1.0F, 0.0F, 0.0F}};
    const RearCamera from{cameraThrough({5.0F, 2.0F, 7.0F}, axes, -0.3F, 0.1F, -0.05F, 0.15F), 2.0F};
    // It looks along -x, and its right is -z
    const auto at = [&](float right, float up) {
        return inPicture(from, {5.0F - 10.0F, 2.0F + 10.0F * up, 7.0F - 10.0F * right});
    };
    const auto bottomLeft = at(-0.3F, -0.05F);
    CHECK(bottomLeft[0] == doctest::Approx(-1.0F).epsilon(1e-5));
    CHECK(bottomLeft[1] == doctest::Approx(1.0F).epsilon(1e-5));
    const auto topRight = at(0.1F, 0.15F);
    CHECK(topRight[0] == doctest::Approx(1.0F).epsilon(1e-5));
    CHECK(topRight[1] == doctest::Approx(-1.0F).epsilon(1e-5));
    const auto middle = at(-0.1F, 0.05F);
    CHECK(std::abs(middle[0]) < 1e-5F);
    CHECK(std::abs(middle[1]) < 1e-5F);
}

TEST_CASE("the HUD's mirror looks back over the roof, 64 degrees across") {
    // A car at (100, 3, 40) with its nose along +x: its left, +x in its own axes, is then -z
    const Mat4 car{0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 100, 3, 40, 1};
    const RearCamera from = MirrorStrip::camera(car);
    CHECK(from.camera.position[0] == doctest::Approx(99.65F));
    CHECK(from.camera.position[1] == doctest::Approx(4.08F));
    CHECK(from.camera.position[2] == doctest::Approx(40.0F));
    // Behind the car, level with it and to its left: right of the picture's middle, which the strip turns
    // round
    const auto left = inPicture(from, {99.65F - 20.0F, 4.08F, 40.0F - 5.0F});
    const float across = std::tan(32.0F * std::numbers::pi_v<float> / 180.0F);
    CHECK(left[0] == doctest::Approx(0.25F / across / std::cos(0.035F)).epsilon(1e-4));
    // It looks a little down, so what is level is over the middle
    CHECK(left[1] == doctest::Approx(-std::tan(0.035F) / (across / 4.0F)).epsilon(1e-4));
}

TEST_CASE("the HUD's mirror has round corners and a dark rim") {
    const glsl::vec2 half{230.0, 57.5};
    CHECK(glsl::outsideBox({0.0, 0.0}, half, 14.0) == doctest::Approx(-57.5));
    CHECK(glsl::outsideBox({230.0, 0.0}, half, 14.0) == doctest::Approx(0.0));
    CHECK(glsl::outsideBox({-230.0, 57.5}, half, 14.0) == doctest::Approx(14.0 * (std::sqrt(2.0) - 1.0)));
    const glsl::vec3 light{0.2, 0.5, 2.0};
    CHECK(glsl::framed(light, -5.0).z == doctest::Approx(2.0));
    CHECK(glsl::framed(light, -1.0).z == doctest::Approx(0.006));
    // The lighter line is a quarter of the way to 0.6
    CHECK(glsl::framed(light, -3.0).x == doctest::Approx(0.3));
}

} // namespace
