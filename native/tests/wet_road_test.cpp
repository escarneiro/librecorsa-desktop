// Which lamps a wet road mirrors, against the web's own code (tools/wet-road-reference.ts), and how wet it is
#include "render/wet_road.hpp"

#include "sim/puddles.hpp"
#include "sim/wet_tyre.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

Vector3 placeOf(const Json& from) {
    return {from[0].get<double>(), from[1].get<double>(), from[2].get<double>()};
}

/// The web normalizes and takes lengths in another order
void checkAlike(const std::vector<double>& mine, const Json& theirs) {
    REQUIRE(mine.size() == theirs.size());
    for (std::size_t i = 0; i < mine.size(); i++) {
        CAPTURE(i);
        CHECK(mine[i] == doctest::Approx(theirs[i].get<double>()).epsilon(1e-12));
    }
}

} // namespace

TEST_CASE("a wet road shows the lamps that the web's does") {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/wet_road_reference.json");
    REQUIRE(in);
    const Json all = Json::parse(in);
    const std::map<std::string, WaterDetail> details{
        {"low", WaterDetail::Plain}, {"medium", WaterDetail::Puddles}, {"high", WaterDetail::Full}};
    std::size_t lampsShown = 0;
    std::size_t aimedShown = 0;
    std::size_t beamsShown = 0;
    std::size_t left = 0;
    for (std::size_t n = 0; n < all.size(); n++) {
        CAPTURE(n);
        const Json& c = all[n];
        const Vector3 eye = placeOf(c["eye"]);
        const WaterDetail detail = details.at(c["quality"].get<std::string>());
        std::vector<RoadLamp> lamps;
        for (const Json& l : c["lamps"]) {
            RoadLamp& lamp = lamps.emplace_back();
            lamp.at = placeOf(l["at"]);
            lamp.light = l["light"].get<std::array<double, 3>>();
            lamp.radius = l["radius"].get<double>();
            if (!l["aim"].is_null()) {
                lamp.aim = placeOf(l["aim"]);
                lamp.edge = l["edge"].get<double>();
            }
        }
        std::vector<RoadBeam> beams;
        for (const Json& b : c["beams"])
            beams.push_back(
                {placeOf(b["at"]), placeOf(b["aim"]), b["strength"].get<double>(), b["range"].get<double>()});

        const std::vector<RoadLamp> shown = pickRoadLamps(lamps, eye, detail);
        REQUIRE(shown.size() == c["shownLamps"].size());
        CHECK(shown.size() <= kMostRoadLamps);
        for (std::size_t i = 0; i < shown.size(); i++) {
            const RoadLamp& lamp = shown[i];
            const Vector3 aim = lamp.aim.value_or(Vector3{0.0, 0.0, 1.0});
            // The renderer's own least
            checkAlike({lamp.at.x, lamp.at.y, lamp.at.z, std::max(0.02, lamp.radius), lamp.light[0],
                        lamp.light[1], lamp.light[2], aim.x, aim.y, aim.z, lamp.aim ? lamp.edge : -2.0},
                       c["shownLamps"][i]);
            aimedShown += lamp.aim ? 1 : 0;
        }
        const std::vector<RoadBeam> pools = pickRoadBeams(beams, eye, detail, c["night"].get<double>());
        REQUIRE(pools.size() == c["shownBeams"].size());
        CHECK(pools.size() <= kMostRoadBeams);
        for (std::size_t i = 0; i < pools.size(); i++) {
            const RoadBeam& pool = pools[i];
            checkAlike({pool.at.x, pool.at.y, pool.at.z, pool.strength, pool.aim.x, pool.aim.y, pool.aim.z,
                        std::max(1.0, pool.range)},
                       c["shownBeams"][i]);
        }
        lampsShown += shown.size();
        beamsShown += pools.size();
        left += lamps.size() - shown.size();
    }
    CHECK(lampsShown > 500);
    CHECK(aimedShown > 60);
    CHECK(beamsShown > 100);
    CHECK(left > 300);
}

TEST_CASE("a road is as wet as the water on it") {
    CHECK_FALSE(WetRoad().any());
    CHECK_FALSE(WetRoad({0.0, 0.0, 1.0}).any());
    const WetRoad road({1.2, 0.3, 0.6});
    CHECK(road.any());
    CHECK(road.mirrorsLamps());
    CHECK(road.wetness == wetness(1.2));
    CHECK(road.lineWetness == wetness(0.3));
    CHECK(road.puddles == standingWater(1.2));
    CHECK(road.linePuddles == standingWater(0.3));
    CHECK(road.rain == 0.6);
    CHECK(WetRoad({1.0, 1.0, 3.0}).rain == 1.0);
    // Only the line wet, or hardly anything
    CHECK(WetRoad({0.0, 0.1, 0.0}).any());
    CHECK_FALSE(WetRoad({0.0, 0.1, 0.0}).mirrorsLamps());
    CHECK_FALSE(WetRoad({0.01, 0.0, 0.0}).mirrorsLamps());
    CHECK(WetRoad({0.03, 0.0, 0.0}).mirrorsLamps());
}

TEST_CASE("the drops' rings run while it rains") {
    RingClock clock;
    clock.advance(0.05, 0.0);
    CHECK(clock.now() == 0.0);
    clock.advance(0.05, 0.4);
    clock.advance(0.02, 0.4);
    CHECK(clock.now() == doctest::Approx(0.07));
    // A long frame is no leap, and one that isn't time at all nothing
    clock.advance(3.0, 0.4);
    CHECK(clock.now() == doctest::Approx(0.17));
    clock.advance(std::numeric_limits<double>::quiet_NaN(), 0.4);
    clock.advance(-1.0, 0.4);
    CHECK(clock.now() == doctest::Approx(0.17));
    clock.advance(0.05, 0.0);
    CHECK(clock.now() == 0.0);
    // For as long as single precision tells its steps apart
    double most = 0.0;
    for (int i = 0; i < 4 * 36000 + 100; i++) {
        clock.advance(0.1, 1.0);
        most = std::max(most, clock.now());
    }
    CHECK(most > 14399.0);
    CHECK(most < 14401.0);
    CHECK(clock.now() < 20.0);
}
