// Which of the other cars' headlamps light the circuit, against the web's own code
// (tools/road-beams-reference.ts)
#include "render/graphics_plan.hpp"
#include "render/road_beams.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/road_beams_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

GraphicsPlan planOf(const std::string& quality) {
    const std::map<std::string, GraphicsChoice::Quality> qualities{
        {"low", GraphicsChoice::Quality::Low},
        {"medium", GraphicsChoice::Quality::Medium},
        {"high", GraphicsChoice::Quality::High}};
    return graphicsPlan({qualities.at(quality)}, 1.0);
}

Vector3 placeOf(const Json& from) {
    return {from[0].get<double>(), from[1].get<double>(), from[2].get<double>()};
}

} // namespace

TEST_CASE("the circuit is lit by the other cars that light the web's") {
    std::size_t shown = 0;
    std::size_t left = 0;
    std::size_t n = 0;
    for (const Json& c : reference().at("picks")) {
        CAPTURE(n);
        n++;
        std::vector<RoadBeam> beams;
        for (const Json& b : c.at("beams"))
            beams.push_back(
                {placeOf(b["at"]), placeOf(b["aim"]), b["strength"].get<double>(), b["range"].get<double>()});
        std::vector<RoadBeam> mine =
            nearestBeams(beams, placeOf(c.at("eye")), planOf(c.at("quality")).othersBeams);
        left += beams.size() - mine.size();
        // A dark one takes a place in the web too
        std::erase_if(mine, [](const RoadBeam& beam) { return !(beam.strength > 0.0); });
        const Json& theirs = c.at("shown");
        REQUIRE(mine.size() == theirs.size());
        for (std::size_t i = 0; i < mine.size(); i++) {
            const RoadBeam& b = mine[i];
            // The range that the renderer gives the card
            CHECK(std::vector{b.at.x, b.at.y, b.at.z, b.strength, b.aim.x, b.aim.y, b.aim.z,
                              std::max(1.0, b.range)} == theirs[i].get<std::vector<double>>());
        }
        shown += mine.size();
    }
    CHECK(n == 240);
    CHECK(shown > 600);
    CHECK(left > 600);
    const std::vector<RoadBeam> many(20, RoadBeam{{}, {0.0, 0.0, 1.0}, 1.0, 10.0});
    CHECK(nearestBeams(many, {}, 20).size() == kMostOthersBeams);
    CHECK(nearestBeams(many, {}, 0).empty());
}

TEST_CASE("the circuit is lit as the web's is on each graphics preset") {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/render/shaders/wet_lamp.glsl");
    REQUIRE(in);
    std::stringstream text;
    text << in.rdbuf();
    const std::string shader = text.str();
    /// A constant of the shader's
    const auto number = [&shader](const std::string& name, std::size_t part = 0) {
        std::size_t at = shader.find(" " + name + " = ");
        REQUIRE(at != std::string::npos);
        at = shader.find_first_of("0123456789",
                                  shader.find('=', at) + (shader.compare(at - 4, 4, "vec3") == 0 ? 7 : 1));
        for (; part > 0; part--)
            at = shader.find(", ", at) + 2;
        return std::stod(shader.substr(at));
    };
    for (const auto& [quality, look] : reference().at("look").items()) {
        CAPTURE(quality);
        const GraphicsPlan plan = planOf(quality);
        CHECK(plan.othersBeams == look.at("most").get<std::size_t>());
        CHECK(plan.othersBeamsShaped == look.at("shaped").get<bool>());
        for (std::size_t i = 0; i < 3; i++)
            CHECK(std::abs(number("OTHERS_LIGHT", i) - look.at("colour")[i].get<double>()) < 1e-6);
        CHECK(std::abs(number("POOL_ENDS") - look.at("cone")[0].get<double>()) < 5e-5);
        CHECK(std::abs(number("CONE_WHOLE") - look.at("cone")[1].get<double>()) < 5e-6);
    }
}
