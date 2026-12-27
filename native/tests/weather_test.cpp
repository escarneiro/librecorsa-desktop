#include "sim/weather.hpp"

#include "sim/day_clock.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <fstream>
#include <limits>
#include <string>

// Against the web version's sim/weather.ts (tools/weather-reference.ts), to the last bit

namespace weather_test {

using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/weather_reference.json");
        REQUIRE(file);
        return Json::parse(file);
    }();
    return all;
}

/// Hour, cloud, rain, air, road, wind x and z, water off the line and on it
void checkNow(const lcd::Weather& w, const Json& web, std::size_t from) {
    const std::array<double, 9> ours{w.hour(),   w.cloud(),  w.rain(),  w.air(),      w.road(),
                                     w.wind().x, w.wind().z, w.water(), w.lineWater()};
    for (std::size_t i = 0; i < ours.size(); i++) {
        CAPTURE(i);
        REQUIRE(ours[i] == web[from + i].get<double>());
    }
}

TEST_CASE("the weather goes on as the web's") {
    REQUIRE(reference()["runs"].size() == 45);
    for (const Json& run : reference()["runs"]) {
        const std::string kind = run["weather"];
        CAPTURE(kind);
        CAPTURE(run["timeOfDay"].get<std::string>());
        lcd::Weather w(reference()["length"],
                       {.kind = lcd::weatherOf(kind).value(),
                        .hour = lcd::hourOf(run["timeOfDay"].get<std::string>()).value(),
                        .pace = run["timeScale"],
                        .seed = run["seed"]});
        checkNow(w, run["first"], 0);
        for (const Json& step : run["steps"]) {
            w.sweep(step[0], step[1], step[2], step[3]);
            w.advance(step[4]);
            REQUIRE(w.waterAt(step[5], step[6], step[7]) == step[8].get<double>());
            checkNow(w, step, 9);
        }
        const double hour = w.hour();
        const double water = w.water();
        const double nothing = std::numeric_limits<double>::quiet_NaN();
        w.advance(nothing);
        w.advance(-1.0);
        w.sweep(nothing, 0.0, 30.0, 1.0);
        w.sweep(10.0, 0.0, 30.0, -1.0);
        CHECK(w.hour() == hour);
        CHECK(w.water() == water);
        CHECK(w.waterAt(nothing, 0.0, 0.0) == water);
    }
}

TEST_CASE("no time, or time run backwards, sweeps nothing off the line") {
    lcd::Weather w(4000.0, {.kind = lcd::WeatherKind::HeavyRain, .hour = 14.0});
    w.advance(1.0);
    const double before = w.lineWater();
    REQUIRE(before > 0.0);
    w.sweep(100.0, 0.0, 60.0, -5.0);
    CHECK(w.lineWater() == before);
    w.sweep(100.0, 0.0, 60.0, 5.0);
    CHECK(w.lineWater() < before);
}

TEST_CASE("water gathers where the web's does") {
    REQUIRE(reference()["puddles"].size() == 1500);
    for (const Json& p : reference()["puddles"]) {
        const double half = p[4].is_null() ? std::numeric_limits<double>::quiet_NaN() : p[4].get<double>();
        REQUIRE(lcd::puddleShare(p[0], p[1], p[2], p[3], half) == p[5].get<double>());
    }
}

TEST_CASE("the kinds of weather have the web's names") {
    CHECK(lcd::weatherOf("clear") == lcd::WeatherKind::Clear);
    CHECK(lcd::weatherOf("drying") == lcd::WeatherKind::Drying);
    CHECK(lcd::weatherOf("dynamic") == lcd::WeatherKind::Dynamic);
    CHECK(!lcd::weatherOf("snow"));
}

} // namespace weather_test
