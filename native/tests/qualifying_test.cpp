#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/qualifying.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

/// Against what the web's own code did (tools/qualifying-reference.ts), to the last bit
namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(kRepository / "native/tests/qualifying_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

/// The tool has -1 for none
std::optional<double> some(const Json& of) {
    return of.get<double>() >= 0.0 ? std::optional(of.get<double>()) : std::nullopt;
}

} // namespace

TEST_CASE("qualifying: the clock, the laps that count and the last one are the web's") {
    REQUIRE(reference()["drives"].size() == 30);
    for (const Json& of : reference()["drives"]) {
        lcd::QualifyingClock clock(of["seconds"]);
        const std::optional<double> ends = some(of["ends"]);
        double t = 0.0;
        for (const Json& web : of["frames"]) {
            t += web[0].get<double>();
            if (ends && t > *ends)
                clock.end();
            const auto stage = clock.update(web[0], {.laps = web[1],
                                                     .last = some(web[2]),
                                                     .lastCounts = web[3] == 1,
                                                     .now = web[4],
                                                     .deleted = web[5] == 1,
                                                     .autopilot = web[6] == 1});
            REQUIRE(static_cast<int>(stage) == web[7].get<int>());
            REQUIRE(clock.stage() == stage);
            REQUIRE(clock.left() == web[8].get<double>());
            REQUIRE(clock.best() == some(web[9]));
            REQUIRE(clock.counts() == (web[10] == 1));
        }
    }
}

TEST_CASE("qualifying: a lap's time that goes back a little is the same lap") {
    for (const double back : {50.0, 51.0}) {
        lcd::QualifyingClock clock(100.0);
        clock.update(1.0, {.laps = 1, .now = 5000.0, .deleted = true});
        CHECK(!clock.counts());
        // More than 50 ms (`update` in the web's qualifying.ts), and a new one is under way that counts
        clock.update(1.0, {.laps = 1, .now = 5000.0 - back});
        CHECK(clock.counts() == (back > 50.0));
    }
}

TEST_CASE("qualifying: the others' laps and who starts where are the web's") {
    for (const Json& of : reference()["times"])
        CHECK(lcd::qualifyingLap(of[0], of[1]) == of[2].get<double>());
    for (const Json& of : reference()["orders"]) {
        std::vector<std::optional<double>> laps;
        for (const Json& lap : of["laps"])
            laps.push_back(lap.is_null() ? std::nullopt : std::optional(lap.get<double>()));
        CHECK(lcd::qualifyingOrder(laps) == of["order"].get<std::vector<std::size_t>>());
    }
}

TEST_CASE("qualifying: the lap that the others' times are taken from is the web's") {
    for (const Json& of : reference()["laps"]) {
        const std::string car = of["car"];
        const bool hilly = of["where"] == "hilly";
        CAPTURE(car);
        CAPTURE(hilly);
        const lcd::Track track(lcd::loadTrack(kRepository / (hilly ? "native/tests/hilly_track.json"
                                                                   : "test-content/tracks/test_pad/track_data.json")));
        const lcd::DrivenCar like(lcd::ownCar(car), track);
        lcd::UsualLap lap(like);
        const int frames = of["frames"];
        CHECK(!lap.drive(frames - 1));
        CHECK(!lap.time());
        CHECK(lap.drive(5));
        CHECK(lap.time() == of["ms"].get<double>());
    }
}
