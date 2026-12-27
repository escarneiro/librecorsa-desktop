// The light on the water that tyres throw up, against the web's own code (tools/tyre-spray-reference.ts)
#include "render/spray_look.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& sprayLightReference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/tyre_spray_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

} // namespace

TEST_CASE("the spray's shader is told of the light as the web's") {
    const Camera camera = cameraAt({3.0F, 1.0F, 2.0F}, {0.0F, 1.0F, 5.0F}, {0.0F, 1.0F, 0.0F}, 1.0F);
    Daylight light{};
    light.haze = {0.1F, 0.2F, 0.3F, 0.4F};
    for (const Json& c : sprayLightReference().at("lights")) {
        CAPTURE(c.dump());
        std::vector<RoadBeam> beams;
        for (const Json& b : c.at("beams")) {
            const auto v = b.get<std::array<double, 8>>();
            beams.push_back({{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, v[6], v[7]});
        }
        const auto sun = c.at("sun").get<std::array<double, 4>>();
        RainScene scene;
        scene.day = c.at("day").get<double>();
        scene.toSun = {static_cast<float>(sun[0]), static_cast<float>(sun[1]), static_cast<float>(sun[2])};
        scene.sun = sun[3];
        scene.beams = beams;
        const SprayFrame out = sprayFrame(scene, camera, 1.5F, light, true);
        std::vector<float> mine{out.around[0], out.around[1], out.around[2], out.right[3], out.toSun[0],
                                out.toSun[1],  out.toSun[2],  out.sun[0],    out.sun[1],   out.sun[2],
                                out.glow[0],   out.glow[1],   out.glow[2]};
        for (const auto& beam : out.beamAt)
            mine.insert(mine.end(), beam.begin(), beam.end());
        for (const auto& beam : out.beamAim)
            mine.insert(mine.end(), beam.begin(), beam.end());
        const Json& told = c.at("told");
        REQUIRE(mine.size() == told.size());
        for (std::size_t i = 0; i < mine.size(); i++) {
            CAPTURE(i);
            CHECK(mine[i] == doctest::Approx(told[i].get<double>()).epsilon(1e-6));
        }
        CHECK(out.haze == light.haze);
        CHECK(out.eye[0] == 3.0F);
        CHECK(out.up[1] == camera.axes.up[1]);
        CHECK(out.right[0] == camera.axes.right[0]);
        CHECK(out.up[3] == 1.0F);
        CHECK(sprayFrame(scene, camera, 1.5F, light, false).up[3] == 0.0F);
    }
}

TEST_CASE("the spray's wisps are the web's") {
    const std::vector<std::uint8_t> mine = sprayWisps();
    CHECK(mine == sprayLightReference().at("wisps").get<std::vector<std::uint8_t>>());
}
