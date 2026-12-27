#include "render/daylight.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <fstream>
#include <vector>

namespace {

using lcd::SkyMoment;

/// The numbers one by one, to a float's own precision
template <class Ours> void same(const Ours& ours, const nlohmann::json& theirs) {
    const auto wanted = theirs.get<std::vector<double>>();
    for (std::size_t i = 0; i < wanted.size(); i++) {
        CAPTURE(i);
        REQUIRE(std::abs(double{ours[i]} - wanted[i]) <= 1e-7 * std::max(1.0, std::abs(wanted[i])));
    }
}

TEST_CASE("the light at every height of the sun is the web's, clear, cloudy and in rain") {
    std::ifstream file(LCD_REPOSITORY "/native/tests/daylight_reference.json");
    const nlohmann::json lights = nlohmann::json::parse(file)["lights"];
    CHECK(lights.size() == 700);
    for (const nlohmann::json& from : lights) {
        const auto [elevation, azimuth, cloud, rain] = from["at"].get<std::array<double, 4>>();
        CAPTURE(elevation);
        CAPTURE(cloud);
        CAPTURE(rain);
        const lcd::SkyLight out = lcd::skyLight({elevation, azimuth, cloud, rain});
        same(out.light.toSun, from["toSun"]);
        same(out.light.sun, from["sun"]);
        same(out.light.fromAbove, from["fromAbove"]);
        same(out.light.fromBelow, from["fromBelow"]);
        same(out.light.haze, from["haze"]);
        same(std::array{out.light.exposure, out.light.surroundings},
             nlohmann::json{from["exposure"], from["surroundings"]});
        CHECK(lcd::nightShare(elevation) == from["night"].get<double>());
        const lcd::SkyLook& sky = out.sky;
        same(sky.toSun, from["sky"]["toSun"]);
        same(std::array{sky.turbidity, sky.rayleigh, sky.night, sky.stars, sky.veil, sky.cover, sky.density},
             from["sky"]["look"]);
        same(out.ground, from["ground"]);
    }
}

TEST_CASE("the day's light has no jump") {
    // A minute's worth at the quickest pace is 15 degrees: a tenth of a second's is a fortieth of one
    lcd::SkyLight before = lcd::skyLight({-30.0, 127.0, 0.0, 0.0});
    for (double e = -30.0; e <= 80.0; e += 0.025) {
        CAPTURE(e);
        const lcd::SkyLight now = lcd::skyLight({e, 127.0, 0.0, 0.0});
        for (std::size_t i = 0; i < 3; i++) {
            REQUIRE(std::abs(now.light.sun[i] - before.light.sun[i]) < 0.02F);
            REQUIRE(std::abs(now.light.fromAbove[i] - before.light.fromAbove[i]) < 0.002F);
            REQUIRE(std::abs(now.light.haze[i] - before.light.haze[i]) < 0.005F);
            REQUIRE(std::abs(now.light.toSun[i] - before.light.toSun[i]) < 0.05F);
        }
        REQUIRE(std::abs(now.light.exposure - before.light.exposure) < 0.002F);
        before = now;
    }
}

TEST_CASE("the picture of the sky is made again as the sun moves on, but not at once") {
    lcd::SkyRenewal renewal;
    const SkyMoment evening;
    // The first, whatever it shows
    CHECK(renewal.due(evening, 0.0));
    CHECK(!renewal.due(evening, 100.0));

    SkyMoment later = evening;
    later.elevation -= 1.0;
    CHECK(!renewal.due(later, 100.0));
    later.elevation -= 0.1;
    CHECK(renewal.due(later, 100.0));
    later.elevation -= 1.1;
    CHECK(!renewal.due(later, 1.0));
    CHECK(!renewal.due(later, 0.4));
    CHECK(renewal.due(later, 0.2));
    CHECK(!renewal.due(later, 0.2));
    later.azimuth += 2.1;
    CHECK(!renewal.due(later, 0.1));
    CHECK(renewal.due(later, 1.3));

    // Another time of day, or other weather
    SkyMoment night = later;
    night.elevation = -40.0;
    CHECK(renewal.due(night, 0.0));
    night.cloud = 0.31;
    CHECK(renewal.due(night, 0.0));
    night.cloud -= 0.06;
    CHECK(!renewal.due(night, 0.0));
    CHECK(renewal.due(night, 1.6));
    night.rain = 0.31;
    CHECK(renewal.due(night, 0.0));
    night.rain -= 0.06;
    CHECK(!renewal.due(night, 1.0));
    CHECK(renewal.due(night, 0.6));

    // The other of the two skies
    CHECK(renewal.due(night, 0.0, true));
    CHECK(!renewal.due(night, 0.0, true));
    CHECK(renewal.due(night, 0.0, false));
}

TEST_CASE("the plain haze is thinner where the air is drawn apart") {
    const SkyMoment clear;
    const SkyMoment wet{14.0, 127.0, 1.0, 0.7};
    const auto haze = [](const SkyMoment& m, bool throughAir) {
        return double{lcd::skyLight(m, throughAir).light.haze[3]};
    };
    CHECK(haze(clear, true) == doctest::Approx(0.28 * haze(clear, false)));
    // Clouds' and rain's own stays as it is
    CHECK(haze(wet, false) - haze(wet, true) == doctest::Approx(0.72 * haze(clear, false)));
}

} // namespace
