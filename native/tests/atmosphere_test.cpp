// The physical sky and the haze of the air against the web version's (tests/atmosphere_reference.json, from
// tools/atmosphere-reference.ts), with the shaders' text read as C++ and the program's own tables
#include "render/air_look.hpp"
#include "render/atmosphere.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>

// The shaders' text, read as C++: with these for GLSL's words, and in double precision
namespace air_glsl {

using std::exp, std::floor, std::max, std::min, std::pow, std::sqrt;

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
    double a = 0, w = 0, r = 0, y = 0;
    vec4() = default;
    vec4(const vec3& v, double d) : rgb(v), xyz(v), a(d), w(d), r(v.x), y(v.y) {}
};
template <class F> vec3 each(const vec3& a, const vec3& b, F f) {
    return {f(a.x, b.x), f(a.y, b.y), f(a.z, b.z)};
}
vec3 operator+(const vec3& a, const vec3& b) {
    return each(a, b, std::plus<>());
}
vec3 operator-(const vec3& a, const vec3& b) {
    return each(a, b, std::minus<>());
}
vec3 operator*(const vec3& a, const vec3& b) {
    return each(a, b, std::multiplies<>());
}
vec3 operator/(const vec3& a, const vec3& b) {
    return each(a, b, std::divides<>());
}
vec3 operator*(const vec3& v, double by) {
    return v * vec3(by);
}
vec4 operator+(const vec4& a, const vec4& b) {
    return {a.rgb + b.rgb, a.a + b.a};
}
vec4 operator*(const vec4& a, double by) {
    return {a.rgb * by, a.a * by};
}
vec3 min(const vec3& a, const vec3& b) {
    return each(a, b, [](double x, double y) { return std::min(x, y); });
}
vec3 max(const vec3& a, const vec3& b) {
    return each(a, b, [](double x, double y) { return std::max(x, y); });
}
double dot(const vec3& a, const vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
vec3 normalize(const vec3& v) {
    return v * (1.0 / std::sqrt(dot(v, v)));
}
double clamp(double x, double low, double high) {
    return std::clamp(x, low, high);
}
vec3 clamp(const vec3& v, double low, double high) {
    return {clamp(v.x, low, high), clamp(v.y, low, high), clamp(v.z, low, high)};
}
template <class T> T mix(const T& a, const T& b, double t) {
    return a * (1.0 - t) + b * t;
}
double smoothstep(double from, double to, double x) {
    const double t = clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

float half(std::uint16_t h) {
    const int power = h >> 10;
    const float part = static_cast<float>(h & 1023) / 1024.0F;
    return power == 0 ? std::ldexp(part, -14) : std::ldexp(1.0F + part, power - 15);
}

/// As a sampler reads it: between its texels too, and past its edges what is at them
vec4 sampled(std::span<const std::byte> table, VkExtent3D size, double u, double v, double w) {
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
using Tables = lcd::AtmosphereTables;
vec3 transmittanceAt(const vec2& at) {
    return sampled(lcd::atmosphereTables().transmittance, Tables::kTransmittance, at.x, at.y, 0.5).rgb;
}
vec3 irradianceAt(const vec2& at) {
    return sampled(lcd::atmosphereTables().irradiance, Tables::kIrradiance, at.x, at.y, 0.5).rgb;
}
vec4 scatteringAt(const vec3& at) {
    return sampled(lcd::atmosphereTables().scattering, Tables::kScattering, at.x, at.y, at.z);
}

#ifdef __clang__
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define float double
#include "render/shaders/atmosphere.glsl"
//
#include "render/shaders/air.glsl"
//
#include "render/shaders/night_glow.glsl"
#undef float

} // namespace air_glsl

namespace {

using Json = nlohmann::json;
using air_glsl::vec3, air_glsl::vec4;

const Json& reference() {
    static const Json all = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/atmosphere_reference.json");
        return Json::parse(file);
    }();
    return all;
}

vec3 three(const Json& j) {
    return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()};
}
vec4 four(const std::array<float, 4>& a) {
    return {vec3(a[0], a[1], a[2]), a[3]};
}

air_glsl::AirLook inShader(const lcd::AirLook& l) {
    return {four(l.toSun), l.height, l.veil, l.deck, l.deckLight, l.night, l.stars, l.sunDisc};
}

lcd::SkyMoment momentOf(const Json& j) {
    return {j["elevation"].get<double>(), j["azimuth"].get<double>(), j["cloud"].get<double>(),
            j["rain"].get<double>()};
}

/// The most that one colour is off, of the brightest one's strength
double apart(const vec3& ours, const vec3& theirs) {
    const double bright = std::max({theirs.x, theirs.y, theirs.z, 1e-9});
    return std::max({std::abs(ours.x - theirs.x), std::abs(ours.y - theirs.y), std::abs(ours.z - theirs.z)}) /
           bright;
}

} // namespace

TEST_CASE("the weather changes the physical sky and its haze as the web's skyLookFor says") {
    int looks = 0;
    for (const Json& c : reference()["looks"]) {
        const lcd::SkyMoment moment{c["elevation"].get<double>(), 40.0, c["cloud"].get<double>(),
                                    c["rain"].get<double>()};
        CAPTURE(c.dump());
        const auto same = [&](double here, const char* name) {
            CAPTURE(name);
            CHECK(here == doctest::Approx(c["look"][name].get<double>()).epsilon(1e-6));
        };
        const lcd::AirLook seen = lcd::airLook(moment, 0.0);
        same(seen.toSun[3], "skyRadianceScale");
        same(seen.veil, "skyOvercast");
        same(seen.stars, "nightStars");
        same(seen.sunDisc, "showSunDisc");
        const lcd::AirLook around = lcd::airAround(moment);
        CHECK(around.toSun[3] == 6.5F);
        CHECK(around.stars == 0.0F);
        CHECK(around.sunDisc == 0.0F);
        same(around.veil, "bakeOvercast");
        for (const lcd::AirLook& look : {seen, around}) {
            same(look.deck, "rainDeck");
            same(look.deckLight, "rainDeckScale");
            same(look.night, "nightSky");
        }
        const lcd::HazeLook haze = lcd::hazeLook(moment, 0.0);
        same(haze.toSun[3], "aerialRadianceScale");
        same(haze.strength, "aerialStrength");
        same(haze.grey, "aerialGrey");
        looks++;
    }
    CHECK(looks == 150);
}

TEST_CASE("the sky and the haze know where the sun and the eye are") {
    for (const Json& c : reference()["skies"]) {
        const lcd::SkyMoment moment = momentOf(c);
        for (std::size_t i = 0; i < 3; i++) {
            const auto there = doctest::Approx(c["toSun"][i].get<double>()).epsilon(1e-5);
            CHECK(lcd::airLook(moment, 0.0).toSun[i] == there);
            CHECK(lcd::hazeLook(moment, 0.0).toSun[i] == there);
        }
        CHECK(lcd::airLook(moment, 250.0).height == 0.25F);
        CHECK(lcd::airLook(moment, -20.0).height == 0.0F);
        CHECK(lcd::hazeLook(moment, 250.0).height == 0.25F);
        CHECK(lcd::hazeLook(moment, -20.0).height == -0.02F);
    }
}

TEST_CASE("the air's light makes the sky that the web's makes") {
    int seen = 0;
    double most = 0.0;
    double sum = 0.0;
    for (const Json& c : reference()["skies"]) {
        const lcd::SkyMoment moment = momentOf(c);
        const double height = c["place"][1].get<double>();
        lcd::AirLook shown = c["bake"].get<bool>() ? lcd::airAround(moment) : lcd::airLook(moment, height);
        if (c["bake"].get<bool>())
            shown.height = static_cast<float>(std::max(height, 0.0) / 1000.0);
        const air_glsl::AirLook look = inShader(shown);
        for (const Json& s : c["seen"]) {
            const vec3 direction = three(s["direction"]);
            // Under the ground's height the web's tables end, and what it shows down there is chance
            if (height < 0.0 && direction.y < 0.01)
                continue;
            // The horizon itself falls between two pixels
            if (std::abs(direction.y) < 0.012)
                continue;
            const vec3 theirs = three(s["light"]);
            const vec3 ours = air_glsl::min(air_glsl::dayLight(direction, look) +
                                                air_glsl::nightGlow(direction) * look.night,
                                            vec3(air_glsl::MOST));
            const double off = apart(ours, theirs);
            CAPTURE(c["elevation"].get<double>());
            CAPTURE(c["cloud"].get<double>());
            CAPTURE(height);
            CAPTURE(direction.y);
            CAPTURE(ours.x);
            CAPTURE(theirs.x);
            CHECK(off < 0.018);
            most = std::max(most, off);
            sum += off;
            seen++;
        }
    }
    MESSAGE("the sky: at most " << most << " apart, " << sum / seen << " on average, " << seen << " places");
    CHECK(seen == 1897);
    CHECK(sum / seen < 0.0016);
}

TEST_CASE("far things fade into the air as in the web") {
    int seen = 0;
    double most = 0.0;
    double sum = 0.0;
    const vec3 light(0.4, 0.35, 0.3);
    for (const Json& c : reference()["hazes"]) {
        const vec3 place = three(c["place"]);
        const air_glsl::HazeLook look = [&] {
            const lcd::HazeLook l = lcd::hazeLook(momentOf(c), place.y);
            return air_glsl::HazeLook{four(l.toSun), l.height, l.strength, l.grey};
        }();
        for (const Json& s : c["seen"]) {
            const vec3 way = three(s["point"]) - place;
            const double far = std::sqrt(air_glsl::dot(way, way));
            // The web leaves out the haze under the circuit's start
            if (place.y + way.y < 0.0)
                continue;
            const air_glsl::Air air = air_glsl::hazeBefore(way * (1.0 / far), far / 1000.0, look);
            const double off = apart(light * air.left + air.light, three(s["light"]));
            CAPTURE(c["elevation"].get<double>());
            CAPTURE(far);
            CAPTURE(way.y);
            // The web works out near places from half a metre's precision
            CHECK(off < 0.0075);
            most = std::max(most, off);
            sum += off;
            seen++;
        }
    }
    MESSAGE("the haze: at most " << most << " apart, " << sum / seen << " on average, " << seen << " places");
    CHECK(seen == 28 * 32 - 14 * 2);
    CHECK(sum / seen < 0.0003);
}

TEST_CASE("places lower than the circuit's start are as hazy as those just over it") {
    const vec3 level(1.0, 0.0, 0.0);
    const vec3 down(0.8, -0.6, 0.0);
    const vec3 up(0.8, 0.6, 0.0);
    // Both over the ground: as they are
    CHECK(air_glsl::overGround(0.03, level, 2.0) == 0.03);
    CHECK(air_glsl::overGround(0.03, down, 0.04) == 0.03);
    // Both lifted until the lower one is at the ground: the eye's height, then what is left of the way down
    // to it
    CHECK(air_glsl::overGround(-0.02, level, 2.0) == 0.0);
    CHECK(air_glsl::overGround(-0.02, up, 0.1) == 0.0);
    CHECK(air_glsl::overGround(0.01, down, 0.1) == doctest::Approx(0.06));
    CHECK(air_glsl::overGround(-0.02, down, 0.1) == doctest::Approx(0.06));
}

TEST_CASE("from a hill the horizon is lower, and the sun sets there") {
    // From 260 m it is half a degree under level
    CHECK_FALSE(air_glsl::meetsGround(0.26, -0.005));
    CHECK(air_glsl::meetsGround(0.26, -0.0095));
    const double dip = -std::sqrt(1.0 - std::pow(6360.0 / 6360.26, 2));
    CHECK(air_glsl::leftOfSun(0.26, dip).x == doctest::Approx(air_glsl::leftFromTop(0.26, dip).x / 2.0));
    CHECK(air_glsl::leftOfSun(0.26, dip - 0.005).x == 0.0);
    CHECK(air_glsl::leftOfSun(0.26, dip + 0.005).x == air_glsl::leftFromTop(0.26, dip + 0.005).x);
}

TEST_CASE("nothing within ten metres is hazy, and everything past forty is") {
    const lcd::HazeLook l = lcd::hazeLook({35.0, 90.0, 0.0, 0.0}, 0.0);
    const air_glsl::HazeLook look{four(l.toSun), 0.0, l.strength, l.grey};
    // Of the haze that the air alone would make, the share that is shown
    const auto shown = [&](double far) {
        const vec3 level(1.0, 0.0, 0.0);
        const air_glsl::Ray ray{0.0, 0.0, l.toSun[1], l.toSun[0], false};
        return (1.0 - air_glsl::hazeBefore(level, far, look).left.z) /
               (1.0 - air_glsl::airBetween(ray, far).left.z) / l.strength;
    };
    CHECK(shown(0.01) == 0.0);
    CHECK(shown(0.025) == doctest::Approx(0.5));
    CHECK(shown(0.04) == doctest::Approx(1.0));
    CHECK(shown(0.1) == doctest::Approx(1.0));
}
