#include "sim/flap_race.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json read =
        Json::parse(std::ifstream(LCD_REPOSITORY "/native/tests/flap_race_reference.json"));
    return read;
}

} // namespace

TEST_CASE("flaps in a race: the car ahead on the road is the web version's") {
    std::size_t found = 0;
    for (const Json& one : reference().at("ahead")) {
        std::vector<lcd::CarOnRoad> others;
        for (const Json& distance : one["others"])
            others.push_back({.car = others.size(), .distance = distance});
        const std::optional<lcd::CarAhead> ahead = lcd::carAheadOnRoad(one["me"], others, one["lap"]);
        REQUIRE(ahead.has_value() == !one["found"].is_null());
        if (!ahead)
            continue;
        found++;
        CHECK(ahead->car == one["found"][0]);
        CHECK(ahead->apart == one["found"][1].get<double>());
        CHECK(ahead->passedHere == one["found"][2].get<double>());
    }
    CHECK(found > 200);
}

TEST_CASE("flaps in a race: who earns them, and when rain shuts them") {
    for (const Json& one : reference().at("earned")) {
        CAPTURE(one.dump());
        const std::optional<double> gap =
            one["gap"].is_null() ? std::nullopt : std::optional(one["gap"].get<double>());
        CHECK(lcd::earnsFlaps(gap, one["laps"]) == one["earns"]);
    }
    std::size_t calls = 0;
    for (const Json& race : reference().at("lockout")) {
        lcd::WetLockout wet;
        for (const Json& step : race) {
            using Call = lcd::WetLockout::Call;
            const std::optional<Call> call = wet.update(step[0], step[1]);
            const Json said = !call                 ? Json()
                              : *call == Call::Shut ? Json("disabled_wet")
                              : *call == Call::Soon ? Json("reenable_countdown")
                                                    : Json("enabled");
            CHECK(said == step[2]);
            CHECK(wet.isShut() == step[3]);
            calls += call ? 1 : 0;
        }
    }
    CHECK(calls > 100);
}
