// The falling rain and the beams in it, against the web's own code (tools/rain-reference.ts)
#include "render/graphics_plan.hpp"
#include "render/rain_look.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <vector>

namespace rain_glsl {

using std::abs, std::max, std::min;

struct vec2 {
    double x = 0, y = 0;
};
struct vec3 {
    std::array<double, 3> v{};
    vec3(double x = 0, double y = 0, double z = 0) : v{x, y, z} {}
    double operator[](int i) const { return v[static_cast<std::size_t>(i)]; }
};
struct vec4 {
    vec3 xyz;
    double w = 0;
};
vec3 operator-(const vec3& a, const vec3& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
double dot(const vec3& a, const vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

#ifdef __clang__
#pragma clang diagnostic ignored "-Wkeyword-macro"
#endif
#define float double
#include "render/shaders/rain_clip.glsl"
#undef float

} // namespace rain_glsl

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& rainReference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/rain_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

using Quality = GraphicsChoice::Quality;
const std::array kQualities{Quality::Low, Quality::Medium, Quality::High};
const std::array<std::string, 8> kClasses{"gt3", "hypercar", "proto", "stock", "classic", "road", "f1", "fs"};

std::vector<RoadBeam> beamsOf(const Json& from) {
    std::vector<RoadBeam> out;
    for (const Json& b : from) {
        const auto v = b.get<std::array<double, 8>>();
        out.push_back({{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, v[6], v[7]});
    }
    return out;
}

/// @param least that single precision may be off
void checkNear(const std::vector<double>& mine, const Json& theirs, double least) {
    REQUIRE(mine.size() == theirs.size());
    for (std::size_t i = 0; i < mine.size(); i++) {
        CAPTURE(i);
        const double other = theirs[i].get<double>();
        CHECK(std::abs(mine[i] - other) <= std::max(least, 1e-6 * std::abs(other)));
    }
}

} // namespace

TEST_CASE("no rain falls where the web's cars keep it out") {
    for (const Json& c : rainReference().at("rooms")) {
        CAPTURE(c.dump());
        std::optional<Vector3> eye;
        if (const Json& e = c.at("eye"); !e.is_null())
            eye = {e[0].get<double>(), e[1].get<double>(), e[2].get<double>()};
        const auto room = cabinRoom(c.at("classId").get<std::string>(), eye);
        REQUIRE(room.has_value() == !c.at("room").is_null());
        if (room)
            checkNear({room->low.x, room->low.y, room->low.z, room->high.x, room->high.y, room->high.z,
                       room->glass.x, room->glass.y, room->glass.z, room->glassAt},
                      c.at("room"), 1e-12);
    }
    std::size_t cut = 0;
    std::size_t gone = 0;
    for (const Json& c : rainReference().at("streaks")) {
        const auto v = c.get<std::array<double, 9>>();
        CAPTURE(c.dump());
        const auto room = cabinRoom(kClasses[static_cast<std::size_t>(v[0])], std::nullopt);
        REQUIRE(room);
        const auto seen = rain_glsl::outsideCabin(
            {v[1], v[2], v[3]}, {v[4], v[5], v[6]}, {room->low.x, room->low.y, room->low.z},
            {room->high.x, room->high.y, room->high.z},
            {{room->glass.x, room->glass.y, room->glass.z}, room->glassAt});
        CHECK(seen.x == doctest::Approx(v[7]).epsilon(1e-9));
        CHECK(seen.y == doctest::Approx(v[8]).epsilon(1e-9));
        cut += seen.y > seen.x && (seen.x > 0.0 || seen.y < 1.0) ? 1 : 0;
        gone += seen.y <= seen.x ? 1 : 0;
    }
    CHECK(cut > 200);
    CHECK(gone > 50);
}

TEST_CASE("as much rain falls as in the web") {
    for (const Json& c : rainReference().at("counts")) {
        CAPTURE(c.dump());
        const GraphicsPlan plan =
            graphicsPlan({kQualities.at(c[1].get<std::size_t>()), c[2].get<double>()}, 1.0);
        CHECK(streaksIn(c[0].get<double>(), plan.streaks) == c[3].get<std::uint32_t>());
    }
}

TEST_CASE("spray from the cars ahead looks like thinner rain") {
    const auto falls = [](double rain, double spray) {
        lcd::RainScene scene;
        scene.rain = rain;
        scene.spray = spray;
        return scene.falls();
    };
    CHECK(falls(0.0, 0.0) == 0.0);
    CHECK(falls(0.3, 0.0) == 0.3);
    CHECK(falls(0.3, 0.4) == 0.3);
    CHECK(falls(0.3, 1.0) == 0.65);
    CHECK(falls(0.0, 7.0) == 0.65);
    CHECK(falls(7.0, 0.0) == 1.0);
}

TEST_CASE("the sun shines on the rain between the clouds") {
    CHECK(sunOnRain({.elevation = 20.0, .azimuth = 0.0, .cloud = 0.0, .rain = 0.0}) == 1.0);
    CHECK(sunOnRain({.elevation = 5.0, .azimuth = 0.0, .cloud = 0.2, .rain = 0.5}) == doctest::Approx(0.26));
    CHECK(sunOnRain({.elevation = -5.0, .azimuth = 0.0, .cloud = 0.0, .rain = 0.0}) == 0.0);
    CHECK(dayLevel({.elevation = 14.0, .azimuth = 0.0, .cloud = 0.0, .rain = 1.0}) == 1.0);
    CHECK(dayLevel({.elevation = 5.5, .azimuth = 0.0, .cloud = 0.5, .rain = 0.0}) == doctest::Approx(0.4));
    CHECK(dayLevel({.elevation = -4.0, .azimuth = 0.0, .cloud = 0.0, .rain = 0.0}) == 0.0);
}

TEST_CASE("the rain's shader gets what the web's does") {
    std::size_t seen = 0;
    double longest = 0.0;
    for (const Json& drive : rainReference().at("drives")) {
        RainLook look;
        const double height = drive.at("height").get<double>();
        for (std::size_t f = 0; f < drive.at("frames").size(); f++) {
            CAPTURE(f);
            const Json& frame = drive.at("frames")[f];
            const std::vector<RoadBeam> beams = beamsOf(frame.at("beams"));
            const auto sun = frame.at("sun").get<std::array<double, 4>>();
            RainScene scene;
            scene.rain = frame.at("rain").get<double>();
            scene.day = frame.at("day").get<double>();
            scene.windX = frame.at("wind")[0].get<double>();
            scene.windZ = frame.at("wind")[1].get<double>();
            scene.toSun = {static_cast<float>(sun[0]), static_cast<float>(sun[1]),
                           static_cast<float>(sun[2])};
            scene.sun = sun[3];
            scene.beams = beams;
            const auto at = frame.at("eye").get<std::array<float, 3>>();
            Camera camera =
                cameraAt(at, {at[0], at[1], at[2] + 1.0F}, {0.0F, 1.0F, 0.0F},
                         static_cast<float>(drive.at("fov").get<double>() * std::numbers::pi / 180.0));
            const RainFrame out = look.frame(frame.at("dt").get<double>(), scene, camera, 1.5F, height);
            if (frame.at("seen").is_null()) {
                CHECK(streaksIn(scene.rain, 4800.0) == 0);
                continue;
            }
            seen++;
            longest = std::max(longest, static_cast<double>(out.eye[3]));
            CHECK(out.around[3] == 0.0F);
            CHECK(out.eye[0] == at[0]);
            std::vector<double> mine{out.eye[3],      out.velocity[0], out.velocity[1], out.velocity[2],
                                     out.velocity[3], out.wind[0],     out.wind[1],     out.wind[2],
                                     out.wind[3],     out.around[0],   out.around[1],   out.around[2],
                                     out.toSun[0],    out.toSun[1],    out.toSun[2],    out.sun[0],
                                     out.sun[1],      out.sun[2]};
            for (const auto& beam : out.beamAt)
                mine.insert(mine.end(), beam.begin(), beam.end());
            for (const auto& beam : out.beamAim)
                mine.insert(mine.end(), beam.begin(), beam.end());
            // The camera's place is in single precision here: over a frame of 4 ms that is some mm/s
            checkNear(mine, frame.at("seen"), 0.02);
            checkNear({mine.begin() + 4, mine.end()},
                      Json(std::vector<Json>(frame.at("seen").begin() + 4, frame.at("seen").end())), 2e-5);
        }
    }
    CHECK(seen > 200);
    CHECK(longest > 60.0);
}

TEST_CASE("the rain keeps out of a car, and its clock never gets coarse") {
    RainLook look;
    const Camera camera = cameraAt({0.0F, 1.0F, 0.0F}, {0.0F, 1.0F, 5.0F}, {0.0F, 1.0F, 0.0F}, 1.0F);
    RainScene scene;
    scene.rain = 0.5;
    const auto room = cabinRoom("road", std::nullopt);
    REQUIRE(room);
    Mat4 toCar{};
    toCar[12] = 7.0F;
    scene.dry = {*room, toCar};
    const RainFrame inside = look.frame(0.01, scene, camera, 1.5F, 700.0);
    CHECK(inside.around[3] == 1.0F);
    CHECK(inside.toCar[12] == 7.0F);
    CHECK(inside.low[0] == static_cast<float>(room->low.x));
    CHECK(inside.high[1] == static_cast<float>(room->high.y));
    CHECK(inside.glass[2] == static_cast<float>(room->glass.z));
    CHECK(inside.glass[3] == static_cast<float>(room->glassAt));
    CHECK(look.frame(14000.0, scene, camera, 1.5F, 700.0).eye[3] > 13999.0F);
    CHECK(look.frame(500.0, scene, camera, 1.5F, 700.0).eye[3] == 0.0F);
}

TEST_CASE("headlights' beams show in the rain where the web's do") {
    std::size_t drawn = 0;
    for (const Json& c : rainReference().at("shafts")) {
        CAPTURE(c.dump());
        const std::vector<RoadBeam> beams = beamsOf(c.at("beams"));
        const std::vector<BeamCone> cones =
            beamCones(beams, c.at("rain").get<double>(), c.at("day").get<double>(),
                      graphicsPlan({kQualities.at(c.at("quality").get<std::size_t>())}, 1.0).beamCars);
        REQUIRE(cones.size() == c.at("cones").size());
        for (std::size_t i = 0; i < cones.size(); i++) {
            std::vector<double> mine(cones[i].toWorld.begin(), cones[i].toWorld.end());
            mine.push_back(cones[i].strength);
            mine.push_back(cones[i].road);
            checkNear(mine, c.at("cones")[i], 2e-6);
            drawn++;
        }
    }
    CHECK(drawn > 200);
}
