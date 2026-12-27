// The headlamps' light in the shaders, whose text is read here as C++, against the web's
// (tests/headlamps_reference.json, from tools/headlamps-reference.ts)
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace headlamp_glsl {

using std::exp, std::max, std::min, std::pow;

struct vec3 {
    double x = 0, y = 0, z = 0;
};
struct vec4 {
    vec3 xyz;
    double w = 0;
};
vec3 operator*(const vec3& v, double by) {
    return {v.x * by, v.y * by, v.z * by};
}
double dot(const vec3& a, const vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
vec3 cross(const vec3& a, const vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
vec3 normalize(const vec3& v) {
    return v * (1.0 / std::sqrt(dot(v, v)));
}
double clamp(double x, double low, double high) {
    return std::clamp(x, low, high);
}
double mix(double a, double b, double share) {
    return a + (b - a) * share;
}
double smoothstep(double low, double high, double x) {
    const double t = std::clamp((x - low) / (high - low), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

#ifdef __clang__
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define float double
#include "render/shaders/flare_glow.glsl"
#include "render/shaders/headlamp.glsl"
#undef float

} // namespace headlamp_glsl

namespace {

const nlohmann::json& lightReference() {
    static const nlohmann::json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/headlamps_reference.json");
        REQUIRE(in);
        return nlohmann::json::parse(in);
    }();
    return all;
}

} // namespace

TEST_CASE("the dipped beam has the web's shape") {
    double most = 0.0;
    for (const nlohmann::json& place : lightReference()["beam"]) {
        const double share = headlamp_glsl::lowBeam(place[0].get<double>(), place[1].get<double>());
        CHECK(share == doctest::Approx(place[2].get<double>()).epsilon(1e-9));
        most = std::max(most, share);
    }
    CHECK(most > 0.5);
}

TEST_CASE("a headlamp gives a place as much light as Three.js's spot light") {
    std::size_t lit = 0;
    for (const nlohmann::json& p : lightReference()["places"]) {
        const auto at = [&](std::size_t i) { return p[i].get<double>(); };
        const headlamp_glsl::Headlamp lamp{{{}, at(3)}, {{at(4), at(5), at(6)}, at(7)}, {{}, at(8)}};
        const headlamp_glsl::vec3 toLamp{-at(0), -at(1), -at(2)};
        const double share = headlamp_glsl::headlampShare(lamp, toLamp, std::sqrt(dot(toLamp, toLamp)));
        CHECK(share == doctest::Approx(at(9)).epsilon(1e-6));
        lit += share > 1e-6 ? 1 : 0;
    }
    CHECK(lit > 100);
}

TEST_CASE("a lamp's glare fades from its middle to its rim") {
    using headlamp_glsl::flareGlow;
    CHECK(flareGlow(0.0) == 1.0);
    CHECK(flareGlow(0.14) == doctest::Approx(0.875));
    CHECK(flareGlow(0.28) == doctest::Approx(0.75));
    CHECK(flareGlow(0.44) == doctest::Approx(0.465));
    CHECK(flareGlow(0.6) == doctest::Approx(0.18));
    CHECK(flareGlow(0.8) == doctest::Approx(0.09));
    CHECK(flareGlow(1.0) == doctest::Approx(0.0));
    CHECK(flareGlow(1.4) == doctest::Approx(0.0));
}
