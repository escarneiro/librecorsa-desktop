#include "render/contact_shadow.hpp"
#include "render/sun_cascades.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

using Json = nlohmann::json;

lcd::Vec3 three(const Json& v) {
    return {v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>()};
}

} // namespace

TEST_CASE("the sun's shadow maps lie as Three.js lays them") {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/sun_cascades_reference.json");
    REQUIRE(in);
    const Json reference = Json::parse(in);
    REQUIRE(reference.at("cases").size() >= 50);
    for (std::size_t c = 0; c < reference.at("cases").size(); c++) {
        CAPTURE(c);
        const Json& expected = reference.at("cases")[c];
        const Json& axes = expected.at("axes");
        lcd::Camera camera{three(expected.at("position")),
                           {three(axes[0]), three(axes[1]), three(axes[2])},
                           expected.at("fieldOfView").get<float>()};
        camera.shiftX = expected.at("shiftX").get<float>();
        lcd::SunShadowShape shape;
        shape.mapSize = expected.at("mapSize").get<double>();
        shape.radius = expected.at("radius").get<double>();
        shape.reach = expected.at("reach").get<double>();
        const auto cascades =
            lcd::sunCascades(camera, expected.at("aspect").get<float>(), three(expected.at("toSun")), shape);
        for (std::size_t i = 0; i < lcd::kSunCascades; i++) {
            CAPTURE(i);
            const lcd::SunCascade& ours = cascades[i];
            const Json& theirs = expected.at("cascades")[i];
            for (std::size_t k = 0; k < 16; k++) {
                CAPTURE(k);
                // Thousands of metres away a 32-bit camera is a tenth of a millimetre off, some hundredths of
                // a pixel
                const double off = k < 12 ? 2e-7 : 3e-5;
                CHECK(std::abs(double{ours.look[k]} - theirs.at("look")[k].get<double>()) < off);
            }
            CHECK(ours.begin == doctest::Approx(theirs.at("depths")[0].get<double>()).epsilon(1e-6));
            CHECK(ours.end == doctest::Approx(theirs.at("depths")[1].get<double>()).epsilon(1e-6));
            CHECK(ours.fadeStart == doctest::Approx(theirs.at("depths")[2].get<double>()).epsilon(1e-6));
            for (std::size_t k = 0; k < 4; k++)
                CHECK(ours.viewport[k] ==
                      doctest::Approx(theirs.at("viewport")[k].get<double>() * shape.mapSize).epsilon(1e-6));
            // What is drawn at a place in the clip space is looked for there in the picture
            const float half = ours.viewport[2] / 2.0F;
            for (std::size_t column = 0; column < 4; column++) {
                const float w = column == 3 ? 1.0F : 0.0F;
                const std::size_t at = column * 4;
                const double across = ours.draw[at] * half + w * (ours.viewport[0] + half);
                const double down = ours.draw[at + 1] * half + w * (ours.viewport[1] + half);
                CHECK(across / (2.0 * shape.mapSize) ==
                      doctest::Approx(ours.look[at]).epsilon(1e-5).scale(1.0));
                CHECK(down / shape.mapSize == doctest::Approx(ours.look[at + 1]).epsilon(1e-5).scale(1.0));
                CHECK(ours.draw[at + 2] == ours.look[at + 2]);
            }
        }
    }
}

TEST_CASE("a car's contact shadow is as dark as the web's canvas draws it") {
    const lcd::Image shade = lcd::contactShade();
    REQUIRE(shade.width == 128);
    REQUIRE(shade.height == 128);
    // Chromium 157's `blur(14px)`, which is only about a Gaussian one, at these columns of these rows
    constexpr std::array columns{0, 8, 16, 24, 32, 48, 64, 100};
    constexpr std::array rows{64, 32, 8, 0, 16};
    constexpr std::array<std::array<int, 8>, 5> theirs{{{2, 12, 35, 74, 123, 199, 216, 92},
                                                        {1, 6, 20, 45, 79, 138, 156, 58},
                                                        {0, 1, 2, 6, 11, 22, 26, 7},
                                                        {0, 0, 1, 1, 3, 6, 8, 2},
                                                        {0, 2, 6, 15, 28, 53, 62, 19}}};
    for (std::size_t y = 0; y < rows.size(); y++)
        for (std::size_t x = 0; x < columns.size(); x++) {
            const auto at = static_cast<std::size_t>(rows[y] * 128 + columns[x]) * 4;
            CAPTURE(rows[y]);
            CAPTURE(columns[x]);
            CHECK(std::abs(int{shade.pixels[at + 3]} - theirs[y][x]) <= 5);
            CHECK(shade.pixels[at] == 0);
        }
}
