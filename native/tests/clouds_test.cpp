// The clouds against the web version's (tests/clouds_reference.json, from tools/clouds-reference.ts): which a
// session has, how the weather changes them, how they drift and are lit, and where their shadow maps lie
#include "render/air_look.hpp"
#include "render/cloud_cascades.hpp"
#include "render/cloud_recipe.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/clouds_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

template <std::size_t N> std::array<double, N> numbers(const Json& from) {
    REQUIRE(from.size() == N);
    std::array<double, N> out{};
    for (std::size_t i = 0; i < N; i++)
        out[i] = from[i].get<double>();
    return out;
}

const char* nameOf(MidCloud kind) {
    return kind == MidCloud::Altocumulus   ? "altocumulus"
           : kind == MidCloud::Altostratus ? "altostratus"
                                           : "none";
}
const char* nameOf(HighCloud kind) {
    return kind == HighCloud::Cirrus         ? "cirrus"
           : kind == HighCloud::Cirrostratus ? "cirrostratus"
           : kind == HighCloud::Cirrocumulus ? "cirrocumulus"
                                             : "none";
}

CloudRecipe picked(const Json& session) {
    return pickClouds(session["seed"].get<std::uint32_t>(), session["start"][0].get<double>(),
                      session["start"][1].get<double>());
}

TEST_CASE("a session's clouds are the web's for its seed") {
    for (const Json& session : reference()["sessions"]) {
        const CloudRecipe r = picked(session);
        const Json& web = session["recipe"];
        CAPTURE(session["seed"].get<std::uint32_t>());
        CHECK(r.repeat == web["repeat"].get<double>());
        CHECK(r.offset == numbers<2>(web["offset"]));
        CHECK(r.shapeOffset == numbers<3>(web["shapeOffset"]));
        CHECK(r.calmDrift == web["calmDriftRad"].get<double>());
        CHECK(r.cumulusBase == web["cumulusBase"].get<double>());
        CHECK(r.fairWeather == web["fairWeather"].get<double>());
        CHECK(r.growth == web["growth"].get<double>());
        CHECK(nameOf(r.mid) == web["mid"].get<std::string>());
        CHECK(r.midAltitude == web["midAltitude"].get<double>());
        CHECK(r.midThickness == web["midThickness"].get<double>());
        CHECK(r.midAmount == web["midAmount"].get<double>());
        CHECK(nameOf(r.high) == web["high"].get<std::string>());
        CHECK(r.highAltitude == web["highAltitude"].get<double>());
        CHECK(r.highAmount == web["highAmount"].get<double>());
        CHECK(r.deckBase == web["deckBase"].get<double>());
        CHECK(r.deckOnset == web["deckOnset"].get<double>());
        CHECK(r.deckLumps == web["deckLumps"].get<double>());
    }
}

TEST_CASE("the weather makes the web's layers of them") {
    std::size_t cloudless = 0;
    for (const Json& session : reference()["sessions"]) {
        const CloudRecipe recipe = picked(session);
        for (const Json& web : session["skies"]) {
            const double cloud = web["cloud"].get<double>();
            const double rain = web["rain"].get<double>();
            CAPTURE(session["seed"].get<std::uint32_t>());
            CAPTURE(cloud);
            CAPTURE(rain);
            const CloudSky sky = cloudSky(recipe, cloud, rain);
            CHECK(sky.coverage == web["coverage"].get<double>());
            bool any = false;
            for (std::size_t i = 0; i < kCloudLayers; i++) {
                CAPTURE(i);
                const CloudLayer& l = sky.layers[i];
                CHECK(std::array{l.altitude, l.height, l.density, l.shape, l.detail, l.exponent, l.bias,
                                 l.filter, l.shadow ? 1.0 : 0.0} == numbers<9>(web["layers"][i]));
                any = any || l.height > 0.0;
            }
            CHECK(sky.any() == any);
            cloudless += any ? 0 : 1;
            CHECK(cloudNames(recipe, cloud, rain) == web["names"].get<std::vector<std::string>>());
            CHECK(underClouds(sky) == web["base"].get<double>());
            const CloudHeights heights = cloudHeights(sky);
            if (any)
                CHECK(std::array{heights.lowest, heights.highest, heights.shadowLowest,
                                 heights.shadowHighest} == numbers<4>(web["heights"]));
        }
    }
    CHECK(cloudless > 0);
}

TEST_CASE("the globe turns as the web's") {
    for (std::size_t i = 0; i < 3; i++)
        for (std::size_t k = 0; k < 3; k++)
            CHECK(toGlobe()[i][k] ==
                  doctest::Approx(reference()["toGlobe"][i][k].get<double>()).epsilon(1e-9));
}

TEST_CASE("the wind drives them as in the web") {
    for (const Json& session : reference()["sessions"]) {
        const CloudRecipe recipe = picked(session);
        for (const Json& web : session["drifts"]) {
            const std::array drift = cloudDrift(recipe, numbers<2>(web["wind"]));
            const auto expected = numbers<2>(web["drift"]);
            const double size = std::hypot(expected[0], expected[1]);
            REQUIRE(size > 0.0);
            CHECK(std::abs(drift[0] - expected[0]) < size * 1e-6);
            CHECK(std::abs(drift[1] - expected[1]) < size * 1e-6);
        }
    }
}

TEST_CASE("the hour and the weather light them as in the web") {
    const Json& looks = reference()["looks"];
    REQUIRE(looks.size() > 200);
    for (const Json& web : looks) {
        const SkyMoment moment{web["elevation"].get<double>(), 0.0, web["cloud"].get<double>(),
                               web["rain"].get<double>()};
        CAPTURE(moment.elevation);
        CAPTURE(moment.cloud);
        CAPTURE(moment.rain);
        const CloudLook look = cloudLook(moment);
        CHECK(look.brightness == doctest::Approx(web["cloudsScale"].get<double>()).epsilon(1e-12));
        CHECK(look.grey == doctest::Approx(web["cloudsGrey"].get<double>()).epsilon(1e-12));
        for (std::size_t i = 0; i < 3; i++)
            CHECK(look.nightGlow[i] ==
                  doctest::Approx(web["cloudsNightGlow"][i].get<double>()).epsilon(1e-12));
        // With what the web's version for WebGPU makes of it
        const double closed = std::clamp((moment.cloud - 0.65) / 0.2, 0.0, 1.0);
        CHECK(look.groundShadow == doctest::Approx(web["cloudShadowStrength"].get<double>() *
                                                   (1.0 - closed * closed * (3.0 - 2.0 * closed)))
                                       .epsilon(1e-9));
        CHECK(airLook(moment, 0.0, true).veil ==
              doctest::Approx(web["skyOvercast"].get<double>()).epsilon(1e-6));
    }
}

TEST_CASE("their shadow maps lie where the web's do") {
    for (const Json& web : reference()["cascades"]) {
        const auto m = numbers<16>(web["matrix"]);
        const auto way = [&](std::size_t column) {
            return Vec3{static_cast<float>(m[column * 4]), static_cast<float>(m[column * 4 + 1]),
                        static_cast<float>(m[column * 4 + 2])};
        };
        const float turn = static_cast<float>(web["fov"].get<double>() * 3.14159265358979 / 180.0);
        const Camera camera{way(3), {way(0), way(1), way(2)}, turn};
        const auto count = web["count"].get<std::size_t>();
        const CloudCascades maps =
            cloudCascades(camera, web["aspect"].get<float>(), numbers<3>(web["toSun"]), count);
        for (std::size_t i = 0; i < count; i++) {
            CAPTURE(i);
            const CloudCascade& map = maps.maps[i];
            const Json& expected = web["maps"][i];
            CHECK(map.begin == doctest::Approx(expected["interval"][0].get<double>()).epsilon(1e-9));
            CHECK(map.end == doctest::Approx(expected["interval"][1].get<double>()).epsilon(1e-9));
            CHECK(map.radius == doctest::Approx(expected["radius"].get<double>()).epsilon(1e-5));
            for (std::size_t p = 0; p < web["points"].size(); p++) {
                const auto place = numbers<3>(web["points"][p]);
                const auto on = [&](const std::array<double, 3>& axis, std::size_t k) {
                    return (place[0] * axis[0] + place[1] * axis[1] + place[2] * axis[2] - map.middle[k]) /
                           map.radius;
                };
                // To a tenth of a pixel. The web's maps lie the other way round, which changes nothing
                CHECK(std::abs(-on(maps.right, 0) - expected["seen"][p][0].get<double>()) < 0.0008);
                CHECK(std::abs(on(maps.up, 1) - expected["seen"][p][1].get<double>()) < 0.0008);
            }
        }
    }
}

} // namespace
