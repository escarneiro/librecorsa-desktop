#include "render/sun_glare.hpp"
#include "sim/camera_feel.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/after_effects_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

} // namespace

TEST_CASE("a low sun ahead dazzles as in the web version") {
    REQUIRE(reference().at("dazzling").size() >= 400);
    int some = 0;
    for (const Json& expected : reference().at("dazzling")) {
        CAPTURE(expected.dump());
        const double got = SunGlare::dazzling(
            expected.at("view").get<SunGlare::Direction>(), expected.at("sun").get<SunGlare::Direction>(),
            expected.at("elevation").get<double>(), expected.at("cloud").get<double>(),
            expected.at("rain").get<double>());
        CHECK(got == expected.at("target").get<double>());
        some += got > 0.0 && got < 1.0;
    }
    CHECK(some > 100);
}

TEST_CASE("the eye gets used to it as in the web version") {
    for (const Json& drive : reference().at("eased")) {
        SunGlare glare;
        for (const Json& expected : drive) {
            CAPTURE(expected.dump());
            glare.advance(expected.at("seconds").get<double>(), expected.at("target").get<double>());
            CHECK(glare.now() == expected.at("glare").get<double>());
            CHECK(glare.exposure() == expected.at("exposure").get<double>());
            CHECK(glare.glowsFrom() == expected.at("threshold").get<double>());
        }
    }
}

TEST_CASE("the camera feels speed as in the web version") {
    REQUIRE(reference().at("feel").size() >= 400);
    for (const Json& expected : reference().at("feel")) {
        CAPTURE(expected.dump());
        const Json& w = expected.at("wanted");
        const CameraFeelNow got = cameraFeelNow(
            {w.at("speedFov").get<double>(), w.at("vignette").get<double>(), w.at("radialBlur").get<double>(),
             w.at("shake").get<double>(), w.at("outside").get<bool>()},
            expected.at("onCar").get<bool>(), expected.at("speedKmh").get<double>());
        CHECK(got.widerDeg == expected.at("fov").get<double>());
        CHECK(got.darkening == expected.at("vignette").get<double>());
        CHECK(got.blur == expected.at("blur").get<double>());
        CHECK(got.shake == expected.at("shake").get<double>());
    }
}
