// What the shaders of the water on the driver's glass are told, against the web's own code
// (tools/windscreen-reference.ts)
#include "render/windscreen_look.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <string>

namespace {

namespace glass_look {

using namespace lcd;
using Json = nlohmann::json;
using On = WindscreenWater::On;

Vector3 vectorAt(const Json& from) {
    return {from[0].get<double>(), from[1].get<double>(), from[2].get<double>()};
}

Windscreen glassOf(const Json& from) {
    Windscreen out;
    out.origin = vectorAt(from.at("origin"));
    out.across = vectorAt(from.at("across"));
    out.up = vectorAt(from.at("up"));
    out.out = vectorAt(from.at("out"));
    const auto reach = from.at("reach").get<std::array<double, 4>>();
    out.left = reach[0];
    out.right = reach[1];
    out.bottom = reach[2];
    out.top = reach[3];
    return out;
}

Vec3 single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// @param from the first number of ours
void near(const std::array<float, 4>& ours, const Json& theirs, std::size_t from = 0, double by = 2e-4) {
    for (std::size_t i = 0; i < theirs.size() && from + i < 4; i++)
        CHECK(std::abs(ours[from + i] - theirs[i].get<double>()) <
              by * std::max(1.0, std::abs(theirs[i].get<double>())));
}

} // namespace glass_look
using namespace glass_look;

} // namespace

TEST_CASE("the water on the glass is drawn as the web draws it") {
    std::ifstream in(LCD_REPOSITORY "/native/tests/windscreen_reference.json");
    REQUIRE(in);
    const Json all = Json::parse(in);
    std::size_t sides = 0;
    std::size_t kept = 0;
    std::size_t lost = 0;
    std::size_t visors = 0;
    std::size_t running = 0;
    for (const Json& look : all.at("looks")) {
        const std::string quality = look.at("quality").get<std::string>();
        const std::string carClass = look.at("classId").get<std::string>();
        const bool visor = carClass == "f1";
        WindscreenWater water;
        water.set(quality == "low"      ? WindscreenWater::Amount::low()
                  : quality == "medium" ? WindscreenWater::Amount::medium()
                                        : WindscreenWater::Amount::high());
        Windscreen glass;
        if (!visor) {
            glass = glassOf(look.at("glass"));
            water.setGlass(WindscreenWater::Glass{glass.width(), glass.height(), glass.across, glass.up,
                                                  usualWipers(carClass, look.at("left").get<bool>())});
        }
        const auto turn = look.at("turned").get<std::array<double, 4>>();
        const Quaternion turned{turn[0], turn[1], turn[2], turn[3]};
        const Vector3 ahead = rotated(Vector3{0.0, 0.0, 1.0}, turned);
        WindscreenWater::Frame frame;
        frame.on = visor ? On::Visor : On::Windscreen;
        frame.seconds = 1.0 / 60.0;
        frame.rain = look.at("rain").get<double>();
        frame.aspect = look.at("aspect").get<double>();
        double n = 0.0;
        for (const Json& phase : look.at("phases")) {
            frame.wiperPhase = phase.get<double>();
            frame.body = placement(vectorAt(look.at("place")) +
                                       ahead * (look.at("speed").get<double>() * frame.seconds * n),
                                   turned);
            water.advance(frame);
            n++;
        }

        const std::vector<DrawnDrop> drops = drawnDrops(water);
        REQUIRE(drops.size() == look.at("count").get<std::size_t>());
        for (const Json& expected : look.at("drops")) {
            const DrawnDrop& drop = drops[expected[0].get<std::size_t>()];
            for (std::size_t i = 0; i < 4; i++)
                CHECK(drop.drop[i] == doctest::Approx(expected[i + 1].get<float>()).epsilon(1e-6));
            for (std::size_t i = 0; i < 2; i++)
                CHECK(drop.stretch[i] == doctest::Approx(expected[i + 5].get<float>()).epsilon(1e-6));
            running += drop.stretch[1] != 0.0F;
            CHECK(drop.drop[2] <= largestDrawn(water.on()));
        }

        const Json& at = look.at("camera");
        const auto column = [&](std::size_t i) {
            return Vector3{at[i].get<double>(), at[i + 1].get<double>(), at[i + 2].get<double>()};
        };
        const Camera camera{
            single(column(12)),
            {single(column(0)), single(column(4)), single(column(8))},
            static_cast<float>(look.at("fov").get<double>() * 3.14159265358979323846 / 180.0)};
        const GlassWaterDetail detail = quality == "low"      ? GlassWaterDetail::Low
                                        : quality == "medium" ? GlassWaterDetail::Medium
                                                              : GlassWaterDetail::High;
        Mat4 body;
        for (std::size_t i = 0; i < 16; i++)
            body[i] = static_cast<float>(frame.body[i]);
        const bool own = look.at("has3dWiper").get<bool>();
        const GlassWaterLook ours = glassWaterLook(water, visor ? nullptr : &glass, own, body, camera,
                                                   static_cast<float>(frame.aspect), {1600.0F, 900.0F},
                                                   look.at("light").get<double>(), detail);
        for (std::size_t i = 0; i < 3; i++)
            CHECK(ours.sky[i] == doctest::Approx(look.at("sky")[i].get<double>()).epsilon(1e-6));
        CHECK(ours.extent[2] == 1600.0F);
        CHECK(ours.extent[3] == 900.0F);
        if (visor) {
            visors++;
            CHECK(ours.extent[0] == doctest::Approx(frame.aspect * water.height()));
            continue;
        }
        const Json& front = look.at("windscreen");
        near(ours.rect, front.at("uRect"));
        near(ours.extent, front.at("uExtent"));
        near(ours.directions, front.at("uDirU"));
        near(ours.directions, front.at("uDirV"), 2);
        const bool keeps = front.at("uKeepOnGlass")[0].get<double>() == 1.0;
        CHECK((ours.sky[3] == 1.0F) == keeps);
        (keeps ? kept : lost)++;
        near(ours.mapToScreen, front.at("uMapToScreen"), 0, 1e-3);
        near(ours.screenToMap, front.at("uScreenToMap"), 0, 1e-3);
        // The web's blades are drawn only where the model has none
        CHECK(ours.blades[1] == (own ? 0.0F : 1.0F));
        CHECK(ours.blades[0] == (carClass == "road" ? 2.0F : 1.0F));
        const Json& wipe = front.at("uWipe");
        CHECK(ours.bladeAt[0][3] == doctest::Approx(wipe[0].get<double>()).epsilon(1e-6));
        CHECK(ours.bladeAt[0][2] == doctest::Approx(wipe[1].get<double>()).epsilon(1e-6));
        CHECK(ours.bladeShape[0][3] == doctest::Approx(wipe[2].get<double>()).epsilon(1e-6));
        CHECK(ours.bladeShape[0][2] == 0.0F);
        if (!own) {
            const std::array names{"uBladeA", "uBladeB"};
            for (std::size_t i = 0; i < static_cast<std::size_t>(ours.blades[0]); i++) {
                const Json& blade = front.at(names[i]);
                for (std::size_t k = 0; k < 3; k++)
                    CHECK(ours.bladeAt[i][k] == doctest::Approx(blade[k].get<double>()).epsilon(1e-6));
                for (std::size_t k = 0; k < 2; k++)
                    CHECK(ours.bladeShape[i][k] ==
                          doctest::Approx(front.at("uBladeShape")[k].get<double>()).epsilon(1e-6));
            }
        }
        if (const Json& side = look.at("side"); !side.is_null()) {
            sides++;
            near(ours.sideDirections, side.at("uDirU"));
            near(ours.sideDirections, side.at("uDirV"), 2);
            CHECK(ours.sides[0] == doctest::Approx(side.at("uSideWet")[0].get<double>()).epsilon(1e-6));
            CHECK(ours.sides[1] == doctest::Approx(side.at("uSideSlide")[0].get<double>()).epsilon(1e-6));
            CHECK(ours.sides[2] == doctest::Approx(side.at("uSideStretch")[0].get<double>()).epsilon(1e-6));
            CHECK(ours.sides[3] == side.at("uSideDetail")[0].get<float>());
        }
    }
    CHECK(largestDrawn(On::Windscreen) == doctest::Approx(1.9 * 0.0068));
    CHECK(largestDrawn(On::Visor) == doctest::Approx(0.006));
    CHECK(sides > 5);
    CHECK(kept > 8);
    CHECK(lost > 0);
    CHECK(visors == 6);
    CHECK(running > 10);
}

TEST_CASE("it stays dry under the windscreen and between the doors") {
    Windscreen glass;
    glass.origin = {0.0, 1.1, 0.5};
    glass.across = {1.0, 0.0, 0.0};
    glass.up = {0.0, 0.6, -0.8};
    glass.out = {0.0, 0.8, 0.6};
    const Matrix body =
        placement({40.0, 2.0, -7.0}, aroundAxis({0.0, 1.0, 0.0}, 2.1) * aroundAxis({0.0, 0.0, 1.0}, 0.1));
    const DryCabin dry = dryCabin(glass, body);
    const auto isDry = [&](const Vector3& inCar) {
        const Vector3 at = transformed(inCar, body);
        const auto sum = [&](const std::array<float, 4>& p) {
            return p[0] * at.x + p[1] * at.y + p[2] * at.z + p[3];
        };
        return sum(dry.glass) < 0.0 && std::abs(sum(dry.doors)) < 1.0;
    };
    // The dash, the wheel, the seats and the doors' insides
    CHECK(isDry({0.0, 0.8, 0.5}));
    CHECK(isDry({0.35, 0.9, 0.2}));
    CHECK(isDry({-0.4, 0.5, -0.6}));
    CHECK(isDry({0.78, 0.7, 0.0}));
    // The bonnet, the mirrors and what lies on the glass
    CHECK(!isDry({0.0, 0.9, 1.3}));
    CHECK(!isDry({0.95, 0.9, 0.4}));
    CHECK(!isDry({-0.95, 0.9, 0.4}));
    CHECK(!isDry(glass.origin + glass.out * 0.03));
    // But not the glass itself, which is bent a little
    CHECK(isDry(glass.origin + glass.out * 0.01));
    // From outside all of the car is wet
    const DryCabin none;
    CHECK(none.doors[3] > 1.0F);
}
