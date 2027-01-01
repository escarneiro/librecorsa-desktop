#include "render/graphics_plan.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

TEST_CASE("each graphics preset draws what the web version's does") {
    using Quality = lcd::GraphicsChoice::Quality;
    const std::map<std::string, Quality> qualities{
        {"low", Quality::Low}, {"medium", Quality::Medium}, {"high", Quality::High}};
    const std::map<std::string, lcd::SunShadows> shadows{
        {"none", lcd::SunShadows::None}, {"even", lcd::SunShadows::Even}, {"soft", lcd::SunShadows::Soft}};
    // The web's wet road has as many lamps and beams on Medium and High as it has rings
    // (tools/wet-road-reference.ts)
    const std::map<std::string, lcd::WaterDetail> waters{{"low", lcd::WaterDetail::Plain},
                                                         {"medium", lcd::WaterDetail::Puddles},
                                                         {"high", lcd::WaterDetail::Full}};
    const std::map<std::string, lcd::CloudDetail> clouds{{"low", lcd::CloudDetail::None},
                                                         {"medium", lcd::CloudDetail::Medium},
                                                         {"high", lcd::CloudDetail::High}};
    using Rate = lcd::ReflectionPace::Rate;
    const std::map<std::string, Rate> rates{
        {"off", Rate::Off}, {"medium", Rate::Medium}, {"high", Rate::High}};
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/graphics_plan_reference.json");
    REQUIRE(in);
    const nlohmann::json reference = nlohmann::json::parse(in);
    REQUIRE(reference.size() >= 600);
    for (const nlohmann::json& expected : reference) {
        CAPTURE(expected.dump());
        const lcd::GraphicsPlan plan =
            lcd::graphicsPlan({qualities.at(expected.at("quality")), expected.at("renderScale").get<double>(),
                               expected.at("sharpLow").get<bool>(), expected.at("sharpen").get<bool>()},
                              expected.at("pixelRatio").get<double>());
        CHECK(plan.multisampled == expected.at("multisampled").get<bool>());
        // Smoothed afterwards wherever it isn't drawn with several samples
        CHECK(plan.multisampled != expected.at("smoothed").get<bool>());
        CHECK(plan.groundDetail == (expected.at("quality") != "low"));
        CHECK(plan.carFinishes == plan.groundDetail);
        CHECK(plan.water == waters.at(expected.at("quality")));
        CHECK(plan.reflections == rates.at(expected.at("reflections")));
        CHECK(plan.shadows == shadows.at(expected.at("shadows")));
        CHECK(plan.physicalSky == plan.groundDetail);
        CHECK(plan.airHaze == (expected.at("quality") == "high"));
        CHECK(plan.clouds == clouds.at(expected.at("quality")));
        CHECK(plan.glows == expected.at("glows").get<bool>());
        CHECK(plan.occlusionSamples == expected.at("occlusionSamples").get<int>());
        CHECK(plan.scale == doctest::Approx(expected.at("scale").get<double>()).epsilon(1e-12));
        CHECK(plan.edgeAdaptive == (expected.at("quality") != "low"));
        CHECK(plan.sharpness == doctest::Approx(expected.at("sharpness").get<double>()).epsilon(1e-6));
    }
}

TEST_CASE("a circuit has fewer trees with plainer graphics, and High keeps their detail further out") {
    using Quality = lcd::GraphicsChoice::Quality;
    const auto plan = [](Quality quality) { return lcd::graphicsPlan({quality, 1.0, false, false}, 1.0); };
    CHECK(plan(Quality::Low).trees == 0.5);
    CHECK(plan(Quality::Medium).trees == 0.8);
    CHECK(plan(Quality::High).trees == 1.0);
    CHECK(plan(Quality::Low).treesReach == 1.0);
    CHECK(plan(Quality::Medium).treesReach == 1.0);
    CHECK(plan(Quality::High).treesReach == 1.25);
    // CITY_REACH
    CHECK(plan(Quality::Low).cityReach == 0.6);
    CHECK(plan(Quality::Medium).cityReach == 0.8);
    CHECK(plan(Quality::High).cityReach == 1.0);
}
