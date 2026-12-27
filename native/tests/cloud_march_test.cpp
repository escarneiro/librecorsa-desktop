// The clouds that the eye and the sun see against the web version's (tests/cloud_march_reference.json, from
// tools/cloud-march-reference.ts), with the shaders' text read as C++ and the program's own noise
#include "render/atmosphere.hpp"
#include "render/cloud_field.hpp"

#include "glsl_words.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <span>
#include <vector>

namespace cloud_glsl {

using namespace glsl;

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

/// Noise that repeats, blended between its texels as a sampler does: `kChannels` numbers to a texel
template <std::size_t kChannels>
std::array<double, kChannels> tiled(std::span<const std::byte> noise, std::size_t size, double u, double v,
                                    double w = -1.0) {
    const auto along = [&](double at) {
        const double place = (at - std::floor(at)) * static_cast<double>(size) - 0.5;
        const double first = std::floor(place);
        const auto from = static_cast<std::size_t>(first + static_cast<double>(size)) % size;
        return std::pair{std::array{from, (from + 1) % size}, place - first};
    };
    const auto [x, right] = along(u);
    const auto [y, down] = along(v);
    const auto [z, deep] = w < 0.0 ? std::pair{std::array<std::size_t, 2>{}, 0.0} : along(w);
    std::array<double, kChannels> out{};
    for (std::size_t corner = 0; corner < 8; corner++) {
        const std::size_t i = corner & 1U;
        const std::size_t j = corner >> 1U & 1U;
        const std::size_t k = corner >> 2U;
        const double weight =
            (i == 1 ? right : 1.0 - right) * (j == 1 ? down : 1.0 - down) * (k == 1 ? deep : 1.0 - deep);
        for (std::size_t c = 0; c < kChannels; c++)
            out[c] += weight *
                      static_cast<double>(noise[(((z[k] * size + y[j]) * size) + x[i]) * kChannels + c]) /
                      255.0;
    }
    return out;
}

/// The pattern, and its smaller copies
const std::vector<std::vector<std::byte>>& patterns() {
    static const std::vector<std::vector<std::byte>> all = [] {
        const std::span<const std::byte> whole = lcd::cloudNoise().pattern;
        std::vector<std::vector<std::byte>> out{{whole.begin(), whole.end()}};
        for (std::size_t size = lcd::CloudNoise::kPatternSize / 2; size > 0; size /= 2) {
            std::vector<std::byte> next(size * size * 4);
            for (std::size_t y = 0; y < size; y++)
                for (std::size_t x = 0; x < size * 4; x++) {
                    const std::size_t c = x % 4;
                    const std::size_t at = (y * 2 * size * 2 + x / 4 * 2) * 4 + c;
                    const std::vector<std::byte>& from = out.back();
                    const int sum = std::to_integer<int>(from[at]) + std::to_integer<int>(from[at + 4]) +
                                    std::to_integer<int>(from[at + size * 8]) +
                                    std::to_integer<int>(from[at + size * 8 + 4]);
                    next[y * size * 4 + x] = static_cast<std::byte>((sum + 2) / 4);
                }
            out.push_back(std::move(next));
        }
        return out;
    }();
    return all;
}
vec4 cellsAt(const vec2& at, double blur) {
    const std::size_t level = std::min(static_cast<std::size_t>(blur), patterns().size() - 2);
    const auto read = [&](std::size_t which) {
        const auto t = tiled<4>(patterns()[which], lcd::CloudNoise::kPatternSize >> which, at.x, at.y);
        return vec4(t[0], t[1], t[2], t[3]);
    };
    const double between = blur - static_cast<double>(level);
    const vec4 sharp = read(level);
    return between == 0.0 ? sharp : sharp * (1.0 - between) + read(level + 1) * between;
}
double shapeAt(const vec3& at) {
    return tiled<1>(lcd::cloudNoise().shape, lcd::CloudNoise::kShapeSize, at.x, at.y,
                    at.z - std::floor(at.z))[0];
}
double detailAt(const vec3& at) {
    return tiled<1>(lcd::cloudNoise().detail, lcd::CloudNoise::kDetailSize, at.x, at.y,
                    at.z - std::floor(at.z))[0];
}

vec4 sunMapAt(const vec2& at, int which);

#ifdef __clang__
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
typedef decltype(1.0F) single;
#define float double
#include "render/shaders/atmosphere.glsl"
//
#include "render/shaders/cloud_field.glsl"
//
CloudField field;
CloudCare care;
CloudMaps sunMaps;
#include "render/shaders/clouds.glsl"
//
#include "render/shaders/clouds_from_sun.glsl"
#undef float

/// The map from the sun, worked out where it is looked up; or the same everywhere, for a test
const vec4* flatMap = nullptr;
vec4 sunMapAt(const vec2& at, int which) {
    if (flatMap != nullptr)
        return *flatMap;
    const CloudMap& map = sunMaps.maps[which];
    const double x = map.place.x + (at.x * 2.0 - 1.0) * map.place.z;
    const double y = map.place.y + (at.y * 2.0 - 1.0) * map.place.z;
    return cloudsFromSun(sunbeamAt(sunMaps.right.xyz * x + sunMaps.up.xyz * y), 0.5, which * 0.5);
}

} // namespace cloud_glsl

namespace {

using Json = nlohmann::json;
using cloud_glsl::vec2, cloud_glsl::vec3, cloud_glsl::vec4;

const Json& reference() {
    static const Json all = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/cloud_march_reference.json");
        return Json::parse(file);
    }();
    return all;
}

vec3 three(const Json& j) {
    return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()};
}
vec4 four(const std::array<float, 4>& a) {
    return {a[0], a[1], a[2], a[3]};
}

cloud_glsl::CloudField inShader(const lcd::CloudField& f) {
    cloud_glsl::CloudField out;
    for (std::size_t i = 0; i < 4; i++) {
        const lcd::CloudField::Layer& l = f.layers[i];
        out.layers[i] = {l.from, l.to, l.density, l.shape, l.detail, l.power, l.bias, l.soft};
    }
    out.globeX = four(f.globe[0]);
    out.globeY = four(f.globe[1]);
    out.globeZ = four(f.globe[2]);
    out.detail = four(f.detail);
    out.pattern = four(f.pattern);
    out.heights = four(f.heights);
    out.throwing = four(f.throwing);
    out.toSun = four(f.toSun);
    return out;
}
cloud_glsl::CloudCare inShader(const lcd::CloudCare& c) {
    return {c.steps, c.shortest, c.farthest, c.leastLeft, c.toSun, c.toGround, c.detailed, c.unused};
}
cloud_glsl::CloudMaps inShader(const lcd::CloudMaps& m) {
    cloud_glsl::CloudMaps out;
    out.right = four(m.right);
    out.up = four(m.up);
    out.eye = four(m.eye);
    out.ahead = four(m.ahead);
    for (std::size_t i = 0; i < lcd::kCloudCascades; i++)
        out.maps[i] = {four(m.maps[i].place), four(m.maps[i].span)};
    return out;
}

lcd::CloudDetail detailOf(const Json& c) {
    return c["quality"].get<std::string>() == "medium" ? lcd::CloudDetail::High : lcd::CloudDetail::Medium;
}

/// Sets the shaders' globals to a case's sky
void setSky(const Json& c) {
    const double cloud = c["cloud"].get<double>();
    const double rain = c["rain"].get<double>();
    const lcd::CloudRecipe recipe = lcd::pickClouds(c["seed"].get<std::uint32_t>(), cloud, rain);
    const vec3 sun = three(c["toSun"]);
    cloud_glsl::field = inShader(lcd::cloudField(
        recipe, lcd::cloudSky(recipe, cloud, rain),
        {c["drift"][0].get<double>(), c["drift"][1].get<double>()},
        {static_cast<float>(sun.x), static_cast<float>(sun.y), static_cast<float>(sun.z), 0.0F}));
    cloud_glsl::sunMaps = {};
}

/// The median of some differences, and their average
struct Off {
    double median;
    double average;
};
Off offOf(std::vector<double> all) {
    std::ranges::sort(all);
    double sum = 0.0;
    for (const double x : all)
        sum += x;
    return {all[all.size() / 2], sum / static_cast<double>(all.size())};
}

/// How far the web's rays may start from where they should (m): it takes that from squares of the globe's
/// radius in single floats, which are 4 194 304 apart there
double webRounds(const vec3& way, double near) {
    return 0.75 * 4194304.0 /
           std::sqrt(std::pow(6.36e6 * way.y, 2.0) + 2.0 * 6.36e6 * near * std::abs(way.y) + 1.0);
}

} // namespace

TEST_CASE("the eye sees the web's clouds") {
    for (const Json& c : reference()["cases"]) {
        CAPTURE(c["seed"].get<int>());
        setSky(c);
        cloud_glsl::care = inShader(lcd::cloudCare(detailOf(c)));
        const vec3 eye = three(c["place"]);
        const vec3 ahead = three(c["ahead"]);
        const double jitter = c["jitter"].get<double>();
        double brightest = 0.0;
        for (const Json& s : c["seen"])
            brightest = std::max(brightest, s["light"][1].get<double>());
        std::vector<double> off;
        std::vector<double> frontOff;
        double cover = 0.0;
        double webCover = 0.0;
        for (const Json& s : c["seen"]) {
            const vec3 way = three(s["way"]);
            const cloud_glsl::CloudsSeen ours = cloud_glsl::cloudsBefore(
                eye, way, c["wall"].get<double>() / cloud_glsl::dot(way, ahead), jitter, 0.0);
            const vec3 light = three(s["light"]);
            off.push_back(std::max({std::abs(ours.light.x - light.x) / brightest,
                                    std::abs(ours.light.y - light.y) / brightest,
                                    std::abs(ours.light.z - light.z) / brightest,
                                    std::abs(ours.cover - s["light"][3].get<double>())}));
            // The haze alone
            if (ours.front < 0.0 && s["front"].get<double>() == 5500.0)
                CHECK(off.back() < 0.003);
            cover += ours.cover;
            webCover += s["light"][3].get<double>();
            // How far they are, with the ray from wherever the web's may have started
            const double front = s["front"].get<double>();
            if (c["wall"].get<double>() > 0.0 || front == 5500.0 || way.y < 0.005)
                continue;
            const double height = cloud_glsl::heightOf(eye);
            const double near = cloud_glsl::outOf(eye, height, way, cloud_glsl::field.heights.r);
            const double far = std::min(cloud_glsl::outOf(eye, height, way, cloud_glsl::field.heights.g),
                                        cloud_glsl::care.farthest);
            double least = 1.0;
            for (int i = -12; i <= 12; i++) {
                const cloud_glsl::CloudsSeen from =
                    cloud_glsl::cloudsBetween(eye, way, near + webRounds(way, near) * i / 12.0, far,
                                              cloud_glsl::cloudLight(height, 0.3), jitter, 0.0);
                least = std::min(least, std::abs(from.front / front - 1.0));
            }
            frontOff.push_back(least);
        }
        const Off picture = offOf(off);
        const auto pixels = static_cast<double>(off.size());
        CHECK(picture.median < 0.004);
        CHECK(picture.average < 0.02);
        CHECK(cover / pixels == doctest::Approx(webCover / pixels).epsilon(0.004));
        if (!frontOff.empty()) {
            const Off fronts = offOf(frontOff);
            CHECK(fronts.median < 2e-4);
            CHECK(fronts.average < 0.01);
        }
    }
}

TEST_CASE("the sun sees the web's clouds") {
    for (const Json& c : reference()["cases"]) {
        CAPTURE(c["seed"].get<int>());
        setSky(c);
        cloud_glsl::care = inShader(lcd::sunCare(detailOf(c)));
        std::vector<double> off;
        for (const Json& s : c["fromSun"]) {
            const cloud_glsl::Sunbeam beam = cloud_glsl::sunbeamAt(three(s["through"]));
            // Steps longer than the shortest are as many to the globe's middle as the ray's length makes
            // them: a metre of rounding moves them all, so that some length within it must give all that the
            // web has
            double least = 1e9;
            for (int i = 0; i <= 60; i++) {
                const double longer = (i % 2 == 0 ? 0.05 : -0.05) * i;
                const vec4 ours =
                    cloud_glsl::cloudsFromSun(cloud_glsl::Sunbeam{beam.from, beam.far + longer},
                                              c["jitter"].get<double>(), s["cascade"].get<double>() * 0.5);
                const auto apart = [&](double mine, const char* name, double small) {
                    const double web = s[name].get<double>();
                    return std::abs(mine - web) / std::max(std::abs(web), small);
                };
                least =
                    std::min(least, std::max({apart(ours.r, "front", 100.0), apart(ours.g, "thick", 0.001),
                                              apart(ours.b, "most", 0.1), apart(ours.a, "tail", 1.0)}));
            }
            off.push_back(least);
        }
        const Off maps = offOf(off);
        CHECK(maps.median < 0.01);
        CHECK(maps.average < (c["elevation"].get<double>() > 0.0 ? 0.04 : 0.2));
    }
}

TEST_CASE("the maps know how much cloud is between a place and the sun") {
    int clouded = 0;
    for (const Json& c : reference()["cases"]) {
        if (c["elevation"].get<double>() < 10.0)
            continue; // No sun that throws shadows
        CAPTURE(c["seed"].get<int>());
        setSky(c);
        const lcd::CloudDetail detail = detailOf(c);
        const vec3 eye = three(c["place"]);
        const vec3 ahead = three(c["ahead"]);
        const vec3 sun = three(c["toSun"]);
        const lcd::Camera camera =
            lcd::cameraAt({static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.z)},
                          {static_cast<float>(eye.x + ahead.x), static_cast<float>(eye.y + ahead.y),
                           static_cast<float>(eye.z + ahead.z)},
                          {0.0F, 1.0F, 0.0F}, 0.9F);
        const std::size_t count = lcd::cloudMapCount(detail);
        cloud_glsl::sunMaps = inShader(
            lcd::cloudMaps(lcd::cloudCascades(camera, 1.7F, {sun.x, sun.y, sun.z}, count), camera, count));
        // Finer than the program's, to compare with a step every 10 m
        cloud_glsl::care = {4000.0, 5.0, 0.0, 1e-9, 0.0, 0.0, 0.0, 0.0};
        for (const double far : {30.0, 300.0, 900.0, 1500.0, 2500.0, 3700.0, 5000.0}) {
            CAPTURE(far);
            vec3 at = eye + ahead * far;
            at.y = 0.0;
            const double map = cloud_glsl::cloudToSun(at, cloud_glsl::heightOf(at), 0.0, 0.0, 1, 0.5, 0.0);
            const cloud_glsl::Sunbeam beam = cloud_glsl::sunbeamAt(at);
            // As blurred as the map that covers the place
            const int which =
                cloud_glsl::sunMapFor((cloud_glsl::dot(at - eye, ahead) - lcd::kCloudShadowNear) /
                                          (lcd::kCloudShadowReach - lcd::kCloudShadowNear),
                                      0.5);
            if (which < 0)
                continue; // Behind the camera, which looks up from 160 m
            const double blur = which * 0.5;
            double thick = 0.0;
            for (double gone = 5.0; gone < beam.far; gone += 10.0) {
                const vec3 there = beam.from + sun * -gone;
                const double height = cloud_glsl::heightOf(there);
                const cloud_glsl::Cells cells =
                    cloud_glsl::cellsOver(cloud_glsl::upAt(there, height), height, blur, true);
                if (cells.any)
                    thick += cloud_glsl::cloudIn(cells, there, height, blur, 0.5).density * 10.0;
            }
            CHECK(std::exp(-map) == doctest::Approx(std::exp(-thick)).epsilon(0.02));
            clouded += thick > 0.1 ? 1 : 0;
            // Nothing between a place above the clouds and the sun
            const vec3 above(at.x, cloud_glsl::field.heights.a + 10.0, at.z);
            CHECK(cloud_glsl::cloudToSun(above, cloud_glsl::heightOf(above), 0.0, 0.0, 1, 0.5, 0.0) == 0.0);
        }
    }
    CHECK(clouded > 10);
}

TEST_CASE("clouds between a place and the sun, from a map that is the same everywhere") {
    setSky(reference()["cases"][3]);
    cloud_glsl::field.toSun = {0.0, 1.0, 0.0, 0.0};
    const double top = cloud_glsl::field.heights.a;
    cloud_glsl::sunMaps = {};
    cloud_glsl::sunMaps.right = {1.0, 0.0, 0.0, 1.0};
    cloud_glsl::sunMaps.up = {0.0, 0.0, -1.0, 0.0};
    cloud_glsl::sunMaps.eye = {0.0, 0.0, 0.0, 0.0};
    cloud_glsl::sunMaps.ahead = {0.0, 0.0, -1.0, 1000.0};
    cloud_glsl::sunMaps.maps[0] = {{0.0, 0.0, 2000.0, 0.0}, {0.0, 1.0, 0.0, 0.0}};
    // Clouds from 200 m under the top, which stop 0.01 in each metre and 5 in all, and 2 more behind
    const vec4 flat(200.0, 0.01, 5.0, 2.0);
    cloud_glsl::flatMap = &flat;
    const auto thick = [&](double under, double skip, double radius) {
        const vec3 at(0.0, top - under, -500.0);
        return cloud_glsl::cloudToSun(at, cloud_glsl::heightOf(at), skip, radius, 8, 0.5, 0.3);
    };
    for (const double radius : {0.0, 6.0}) {
        CHECK(thick(100.0, 0.0, radius) == 0.0);
        CHECK(thick(500.0, 0.0, radius) == doctest::Approx(3.0).epsilon(1e-3));
        CHECK(thick(500.0, 100.0, radius) == doctest::Approx(2.0).epsilon(1e-3));
        CHECK(thick(1200.0, 0.0, radius) == doctest::Approx(7.0).epsilon(1e-6));
    }
    // Beside the map, behind the eye, and without maps
    const auto beside = [&](const vec3& at) {
        return cloud_glsl::cloudToSun(at, 0.0, 0.0, 0.0, 8, 0.5, 0.3);
    };
    CHECK(beside({1190.0, 0.0, -500.0}) > 6.99);
    // The farthest one ends little by little
    CHECK(beside({1600.0, 0.0, -500.0}) == doctest::Approx(3.5));
    CHECK(beside({0.0, 0.0, -1600.0}) == doctest::Approx(3.5));
    CHECK(beside({1999.0, 0.0, -500.0}) < 0.02);
    cloud_glsl::sunMaps.maps[1] = {{0.0, 0.0, 4000.0, 0.0}, {1.0, 2.0, 0.0, 0.0}};
    cloud_glsl::sunMaps.right.w = 2.0;
    CHECK(beside({1900.0, 0.0, -500.0}) > 6.99);
    cloud_glsl::sunMaps.right.w = 1.0;
    CHECK(beside({2100.0, 0.0, -500.0}) == 0.0);
    CHECK(beside({0.0, 0.0, 500.0}) == 0.0);
    cloud_glsl::sunMaps.right.w = 0.0;
    CHECK(beside({0.0, 0.0, -500.0}) == 0.0);
    cloud_glsl::flatMap = nullptr;
}

TEST_CASE("each depth of the view has its map, and at their ends one or the other by chance") {
    cloud_glsl::sunMaps = {};
    cloud_glsl::sunMaps.right.w = 3.0;
    cloud_glsl::sunMaps.maps[0].span = {0.0, 0.1, 0.0, 0.0};
    cloud_glsl::sunMaps.maps[1].span = {0.1, 0.4, 0.0, 0.0};
    cloud_glsl::sunMaps.maps[2].span = {0.4, 1.0, 0.0, 0.0};
    const auto mapFor = [](double depth, double chance) { return cloud_glsl::sunMapFor(depth, chance); };
    for (const double chance : {0.01, 0.5, 0.99}) {
        CHECK(mapFor(0.05, chance) == 0);
        CHECK(mapFor(0.2, chance) == 1);
        CHECK(mapFor(0.7, chance) == 2);
        CHECK(mapFor(-0.1, chance) == -1);
    }
    // Half of them where one ends
    CHECK(mapFor(0.1, 0.4) == 1);
    CHECK(mapFor(0.1, 0.6) == 0);
    CHECK(mapFor(0.4, 0.4) == 2);
    CHECK(mapFor(0.4, 0.6) == 1);
    // Fewer and fewer of the last towards its end
    CHECK(mapFor(0.99, 0.3) == 2);
}

TEST_CASE("the steps from the sun lie on planes across an icosahedron's nearest corners") {
    std::vector<vec3> corners;
    const double a = 0.85065080835204;
    const double b = 0.5257311121191336;
    for (const double i : {-1.0, 1.0})
        for (const double j : {-1.0, 1.0}) {
            corners.emplace_back(i * a, j * b, 0.0);
            corners.emplace_back(0.0, i * a, j * b);
            corners.emplace_back(i * b, 0.0, j * a);
        }
    for (int n = 0; n < 60; n++) {
        const double up = 1.0 - (n + 0.5) / 30.0;
        const double around = n * 2.4;
        const vec3 to(std::sqrt(1.0 - up * up) * std::cos(around), up,
                      std::sqrt(1.0 - up * up) * std::sin(around));
        std::ranges::sort(corners, [&](const vec3& x, const vec3& y) { return dot(x, to) > dot(y, to); });
        std::array<int, 3> times{};
        for (int i = 0; i < 1000; i++) {
            const vec3 normal = cloud_glsl::planesFor(to, (i + 0.5) / 1000.0);
            int which = 0;
            while (which < 3 && dot(normal, corners[static_cast<std::size_t>(which)]) < 0.999)
                which++;
            REQUIRE(which < 3);
            times[static_cast<std::size_t>(which)]++;
        }
        double sum = 0.0;
        for (std::size_t i = 0; i < 3; i++)
            sum += std::exp(40.0 * (dot(corners[i], to) - 1.0));
        for (std::size_t i = 0; i < 3; i++)
            CHECK(std::abs(times[i] - 1000.0 * std::exp(40.0 * (dot(corners[i], to) - 1.0)) / sum) <= 1.0);
    }
}

TEST_CASE("only clouds that throw shadows are in the sun's maps") {
    setSky(reference()["cases"][4]);
    cloud_glsl::care = inShader(lcd::sunCare(lcd::CloudDetail::High));
    const auto thick = [] {
        double sum = 0.0;
        for (int i = 0; i < 40; i++)
            sum += cloud_glsl::cloudsFromSun(cloud_glsl::sunbeamAt({i * 500.0, 0.0, 0.0}), 0.5, 0.0).b;
        return sum;
    };
    CHECK(thick() > 0.0);
    cloud_glsl::field.throwing = {0.0, 0.0, 0.0, 0.0};
    CHECK(thick() == 0.0);
}

TEST_CASE("with no step left towards the sun, there is half a cloud") {
    setSky(reference()["cases"][2]);
    const vec3 at(0.0, 1500.0, 0.0);
    CHECK(cloud_glsl::cloudAlong(at, {0.0, 1.0, 0.0}, 1.0, 0.5, 0.9).thick == 0.5);
    CHECK(cloud_glsl::cloudAlong(at, {0.0, 1.0, 0.0}, 1.0, 0.0, 0.9).thick != 0.5);
}
