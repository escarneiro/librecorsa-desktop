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

lcd::Forecast forecastOf(const Json& run) {
    lcd::Forecast out;
    for (const Json& node : run.value("weatherNodes", Json::array()))
        out.push_back({.sky = lcd::skyCoverOf(node["sky"].get<std::string>()).value(),
                       .rainChance = node["rainChance"],
                       .air = node["temperatureC"],
                       .humidity = node["humidityPct"],
                       .wind = node["windSpeedKmh"],
                       .windFrom = node["windDirectionOctant"]});
    return out;
}

TEST_CASE("the weather goes on as the web's") {
    REQUIRE(reference()["runs"].size() == 69);
    for (const Json& run : reference()["runs"]) {
        const std::string kind = run["weather"];
        CAPTURE(kind);
        CAPTURE(run["timeOfDay"].get<std::string>());
        lcd::Weather w(reference()["length"],
                       {.kind = lcd::weatherOf(kind).value(),
                        .hour = lcd::hourOf(run["timeOfDay"].get<std::string>()).value(),
                        .pace = run["timeScale"],
                        .seed = run["seed"],
                        .forecast = forecastOf(run),
                        .forecastSeconds = run.value("weatherDurationS", lcd::kForecastSeconds)});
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

TEST_CASE("each kind of weather is foretold as in the web") {
    REQUIRE(reference()["skies"].size() == lcd::kSkyCovers.size());
    for (std::size_t i = 0; i < lcd::kSkyCovers.size(); i++) {
        const lcd::SkyCover& sky = lcd::kSkyCovers[i];
        const Json& web = reference()["skies"][i];
        CHECK(sky.id == web[0].get<std::string>());
        CHECK(sky.label == web[1].get<std::string>());
        CHECK(sky.cloud == web[2].get<double>());
        CHECK(sky.rain == web[3].get<double>());
        CHECK(sky.rainChance == web[4].get<double>());
        CHECK(sky.humidity == web[5].get<double>());
    }
    REQUIRE(reference()["usual"].size() == 30);
    for (const Json& of : reference()["usual"]) {
        CAPTURE(of["weather"].get<std::string>());
        const lcd::Forecast ours =
            lcd::usualForecast(lcd::weatherOf(of["weather"].get<std::string>()).value(),
                               lcd::hourOf(of["timeOfDay"].get<std::string>()).value(), of["seed"]);
        REQUIRE(ours.size() == of["nodes"].size());
        for (std::size_t i = 0; i < ours.size(); i++) {
            const Json& web = of["nodes"][i];
            CAPTURE(i);
            CHECK(ours[i].sky == lcd::skyCoverOf(web[0].get<std::string>()).value());
            CHECK(ours[i].rainChance == web[1].get<double>());
            CHECK(ours[i].air == web[2].get<double>());
            CHECK(ours[i].humidity == web[3].get<double>());
            CHECK(ours[i].wind == web[4].get<double>());
            CHECK(ours[i].windFrom == web[5].get<int>());
        }
        // What the show before a round says of it
        const lcd::Weather weather(4000.0, {.kind = lcd::weatherOf(of["weather"].get<std::string>()).value(),
                                            .hour = lcd::hourOf(of["timeOfDay"].get<std::string>()).value(),
                                            .seed = of["seed"]});
        CHECK(weather.humidity() == of["nodes"][0][3].get<double>());
    }
    CHECK(!lcd::skyCoverOf("snow"));
    for (const Json& of : reference().at("nearest"))
        CHECK(lcd::nearestSkyCover(of[0], of[1]) == of[2].get<std::size_t>());
}

TEST_CASE("rain that is hardly likely comes as seldom as in the web, and as hard") {
    const lcd::ForecastNode node{.sky = lcd::skyCoverOf("overcast_storm").value()};
    int came = 0;
    for (const Json& of : reference().at("unlikely")) {
        CAPTURE(of.dump());
        lcd::Forecast two{node, node};
        two[0].rainChance = two[1].rainChance = of[1];
        CHECK(lcd::forecastAt(two, 0.0, of[0]).rain == of[2].get<double>());
        came += of[2].get<double>() > 0.0;
    }
    CHECK(came > 10);
}

TEST_CASE("the road warms no further under sliding tyres than the web lets it") {
    lcd::RoadRubber road(1000.0);
    for (int i = 0; i < 3000; i++)
        road.lay(500.0, 0.0, 5e6, 0.05);
    double most = 0.0;
    for (double s = 480.0; s < 520.0; s += 0.5)
        most = std::max(most, road.at(s, 0.0, 0.0, 1.0).warmth(0.0));
    CHECK(most <= 4.5);
    CHECK(most > 4.4);
}

TEST_CASE("a forecast's rain washes the road, and one moment is none") {
    lcd::Weather::Start start{.kind = lcd::WeatherKind::Clear};
    start.forecast = {{.sky = 10, .rainChance = 100.0}};
    lcd::Weather one(4000.0, start);
    one.advance(60.0);
    CHECK(one.rain() == 0.0);
    CHECK(one.rubber.onLine() == doctest::Approx(lcd::kUsualRubber));
    start.forecast.push_back(start.forecast.front());
    lcd::Weather two(4000.0, start);
    two.advance(60.0);
    CHECK(two.rain() == 1.0);
    CHECK(two.rubber.onLine() < 0.64);
    // The road doesn't change where that is turned off
    start.rubberPace = 0.0;
    lcd::Weather still(4000.0, start);
    still.advance(60.0);
    CHECK(still.rubber.onLine() == doctest::Approx(lcd::kUsualRubber));
}

TEST_CASE("begun again, the weather and the road's rubber are as they were at first") {
    using namespace lcd;
    const Weather::Start start{.kind = WeatherKind::Drying, .hour = 9.0, .pace = 60.0, .seed = 4.0, .rubber = 0.3};
    Weather weather(3000.0, start);
    const Weather fresh = weather;
    for (int i = 0; i < 4000; i++) {
        weather.rubber.lay(100.0, 0.0, 3.0, 0.05);
        weather.advance(0.05);
    }
    REQUIRE(weather.hour() != fresh.hour());
    REQUIRE(weather.rubber.onLine() != fresh.rubber.onLine());
    weather.restart();
    CHECK(weather.hour() == fresh.hour());
    CHECK(weather.water() == fresh.water());
    CHECK(weather.lineWater() == fresh.lineWater());
    CHECK(weather.rubber.onLine() == fresh.rubber.onLine());
    CHECK(weatherNow(weather).rubber == fresh.rubber.onLine());
    // It goes on as the first time
    Weather again = fresh;
    weather.advance(600.0);
    again.advance(600.0);
    CHECK(weather.water() == again.water());
}

TEST_CASE("the rubber on the road is the web's") {
    REQUIRE(reference()["rubber"].size() == lcd::kRubberStarts.size());
    for (std::size_t k = 0; k < lcd::kRubberStarts.size(); k++) {
        const Json& run = reference()["rubber"][k];
        CHECK(run["preset"].get<std::string>() == lcd::kRubberStarts[k].id);
        lcd::RoadRubber road(reference()["length"], lcd::rubberOf(run["preset"].get<std::string>()).value(),
                             run["pace"]);
        std::size_t n = 0;
        for (const Json& x : run["steps"]) {
            CAPTURE(k);
            CAPTURE(n);
            n++;
            const auto at = [&x](std::size_t i) { return x[i].get<double>(); };
            road.lay(at(0), at(1) - at(2), at(3), at(4));
            road.wash(at(5), at(6));
            const lcd::RoadRubber::Here here = road.at(at(7), at(8) - at(9), at(10), at(11));
            REQUIRE(here.grip == at(13));
            REQUIRE(here.marbles == at(14));
            REQUIRE(here.rubber == at(15));
            REQUIRE(here.warmth(at(12)) == at(16));
            REQUIRE(road.onLine() == at(17));
        }
        CHECK(n == 1200);
        const double before = road.onLine();
        const double nothing = std::numeric_limits<double>::quiet_NaN();
        road.lay(nothing, 0.0, 9000.0, 1.0);
        road.lay(10.0, 0.0, 9000.0, -1.0);
        road.wash(nothing, 1.0);
        CHECK(road.onLine() == before);
        CHECK(road.at(nothing, 0.0, 0.0, 1.0).grip == 1.0);
    }
    CHECK(!lcd::rubberOf("wet"));
}

TEST_CASE("the kinds of weather have the web's names") {
    CHECK(lcd::weatherOf("clear") == lcd::WeatherKind::Clear);
    CHECK(lcd::weatherOf("drying") == lcd::WeatherKind::Drying);
    CHECK(lcd::weatherOf("dynamic") == lcd::WeatherKind::Dynamic);
    CHECK(!lcd::weatherOf("snow"));
}

} // namespace weather_test
