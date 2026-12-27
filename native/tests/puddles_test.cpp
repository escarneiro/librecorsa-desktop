#include "sim/puddles.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <limits>
#include <vector>

// Against the web version's render/asphalt-sheen.ts (tools/puddles-reference.ts), to the last bit

namespace puddles_test {

using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/puddles_reference.json");
        REQUIRE(file);
        return Json::parse(file);
    }();
    return all;
}

std::vector<lcd::TrackSample> roadOf(const Json& samples) {
    std::vector<lcd::TrackSample> out;
    for (const Json& from : samples) {
        lcd::TrackSample& s = out.emplace_back();
        s.s = from[0];
        s.position = {from[1], from[10], from[2]};
        s.width = from[3];
        s.banking = from[4];
        s.slopeSin = from[5];
        for (std::size_t i = 0; i < s.heights.size(); i++)
            s.heights[i] = from[6 + i];
    }
    return out;
}

TEST_CASE("puddles stand where the web has them") {
    REQUIRE(reference()["roads"].size() == 10);
    std::size_t dry = 0;
    std::size_t deep = 0;
    std::size_t closed = 0;
    for (std::size_t number = 0; number < reference()["roads"].size(); number++) {
        CAPTURE(number);
        const Json& web = reference()["roads"][number];
        const lcd::Puddles ours = lcd::findPuddles(roadOf(web["samples"]));
        CHECK(ours.samples == web["picked"].get<std::vector<std::size_t>>());
        CHECK(ours.halfWidths == web["halfWidths"].get<std::vector<float>>());
        CHECK(ours.closed == web["closed"].get<bool>());
        closed += ours.closed ? 1 : 0;
        const auto strips = web["strips"].get<std::vector<float>>();
        REQUIRE(ours.strips.size() == strips.size());
        for (std::size_t i = 0; i < strips.size(); i++) {
            CAPTURE(i);
            REQUIRE(ours.strips[i] == strips[i]);
            dry += strips[i] < 0.2F ? 1 : 0;
            deep += strips[i] > 0.9F ? 1 : 0;
        }
    }
    CHECK(dry > 100);
    CHECK(deep > 100);
    CHECK(closed >= 5);
}

TEST_CASE("puddles rise with the water on the road as in the web") {
    for (const Json& level : reference()["levels"])
        CHECK(lcd::standingWater(level[0]) == level[1].get<double>());
    CHECK(lcd::standingWater(std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(lcd::findPuddles({}).samples.empty());
}

TEST_CASE("a hollow in a flat road holds water, a hump sheds it") {
    std::vector<lcd::TrackSample> road(40);
    for (std::size_t i = 0; i < road.size(); i++) {
        road[i].s = 4.0 * static_cast<double>(i);
        road[i].position.z = road[i].s;
        road[i].width = 12.0;
        // Too steep for the tyres' own hollows
        road[i].slopeSin = 0.06;
        road[i].heights.fill(i == 10 ? -0.05 : i == 25 ? 0.05 : 0.0);
    }
    const lcd::Puddles puddles = lcd::findPuddles(road);
    const auto least = [&](std::size_t sample) {
        const auto from =
            puddles.strips.begin() + static_cast<std::ptrdiff_t>(sample * lcd::Puddles::kStrips);
        return *std::min_element(from, from + lcd::Puddles::kStrips);
    };
    CHECK(least(10) > 0.7F);
    CHECK(least(25) < 0.5F);
    CHECK_FALSE(puddles.closed);
}

} // namespace puddles_test
