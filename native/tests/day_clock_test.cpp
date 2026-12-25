#include "sim/day_clock.hpp"

#include "sim/drive_state.hpp"
#include "sim/driven_car.hpp"
#include "sim/weather.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <fstream>
#include <string>

namespace {

nlohmann::json reference() {
    std::ifstream file(LCD_REPOSITORY "/native/tests/daylight_reference.json");
    return nlohmann::json::parse(file);
}

TEST_CASE("the sun goes round as the web's, and the air and the road warm up as there") {
    const nlohmann::json from = reference();
    CHECK(from["times"].size() == lcd::timesOfDay().size());
    for (const lcd::TimeOfDay& time : lcd::timesOfDay()) {
        CAPTURE(std::string(time.id));
        CHECK(time.hour == from["times"].at(std::string(time.id)).get<double>());
        CHECK(lcd::hourOf(time.id) == time.hour);
    }
    CHECK(!lcd::hourOf("evening"));
    CHECK(from["hours"].size() == 400);
    for (const nlohmann::json& row : from["hours"]) {
        const auto [hour, cloud, rain, wet, elevation, azimuth, air, road] = row.get<std::array<double, 8>>();
        CAPTURE(hour);
        const lcd::SunPlace sun = lcd::sunAt(hour);
        CHECK(sun.elevation == elevation);
        CHECK(sun.azimuth == azimuth);
        CHECK(lcd::airTemperature(hour, cloud, rain) == air);
        CHECK(lcd::roadTemperature(hour, cloud, rain, wet) == road);
    }
}

TEST_CASE("a clear day goes on as the web's") {
    const nlohmann::json from = reference();
    CHECK(from["days"].size() == 7);
    for (const nlohmann::json& day : from["days"]) {
        CAPTURE(day["from"].get<std::string>());
        lcd::Weather clock(4000.0, {.hour = *lcd::hourOf(day["from"].get<std::string>()),
                                    .pace = day["pace"].get<double>()});
        for (const nlohmann::json& step : day["steps"]) {
            clock.advance(step[0].get<double>());
            REQUIRE(clock.hour() == step[1].get<double>());
            REQUIRE(clock.air() == step[2].get<double>());
            REQUIRE(clock.road() == step[3].get<double>());
        }
        const double hour = clock.hour();
        clock.advance(-1.0);
        CHECK(clock.hour() == hour);
    }
}

} // namespace
