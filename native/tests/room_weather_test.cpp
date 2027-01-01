#include "net/room_weather.hpp"

#include "sim/day_clock.hpp"
#include "sim/road_rubber.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

// Against the web version's sim/weather.ts, `snapshot` and `applySync` (tools/room-weather-reference.ts), to
// the last bit

namespace room_weather_test {

using Json = nlohmann::json;
using lcd::Weather;

lcd::Forecast forecastOf(const Json& conditions) {
    lcd::Forecast out;
    for (const Json& node : conditions.value("weatherNodes", Json::array()))
        out.push_back({.sky = lcd::skyCoverOf(node["sky"].get<std::string>()).value(),
                       .rainChance = node["rainChance"],
                       .air = node["temperatureC"],
                       .humidity = node["humidityPct"],
                       .wind = node["windSpeedKmh"],
                       .windFrom = node["windDirectionOctant"]});
    return out;
}

Weather weatherFrom(double length, const Json& conditions) {
    return {length,
            {.kind = lcd::weatherOf(conditions["weather"].get<std::string>()).value(),
             .hour = lcd::hourOf(conditions["timeOfDay"].get<std::string>()).value(),
             .pace = conditions["timeScale"],
             .seed = conditions["seed"],
             .forecast = forecastOf(conditions),
             .forecastSeconds = conditions.value("weatherDurationS", lcd::kForecastSeconds),
             .rubber = lcd::rubberOf(conditions["surfacePreset"].get<std::string>()).value(),
             .rubberPace = conditions["surfaceTimeScale"]}};
}

/// What `now` in the tool gives
void check(const Weather& w, const Json& web) {
    CHECK(w.hour() == web[0].get<double>());
    CHECK(w.cloud() == web[1].get<double>());
    CHECK(w.rain() == web[2].get<double>());
    CHECK(w.road() == web[3].get<double>());
    CHECK(w.water() == web[4].get<double>());
    CHECK(w.lineWater() == web[5].get<double>());
    CHECK(w.told().passed == web[6].get<double>());
}

TEST_CASE("a room's guests have its host's weather") {
    const char* const wide = std::getenv("LCD_ROOM_WEATHER_REFERENCE");
    std::ifstream file(wide != nullptr ? wide : LCD_REPOSITORY "/native/tests/room_weather_reference.json");
    REQUIRE(file);
    const Json web = Json::parse(file);
    const double length = web["length"];
    REQUIRE(web["evenings"].size() >= 12);
    int evening = 0;
    for (const Json& of : web["evenings"]) {
        CAPTURE(evening);
        evening++;
        Weather guest = weatherFrom(length, of["own"]);
        std::optional<Weather> host;
        int at = 0;
        for (const Json& step : of["steps"]) {
            CAPTURE(at);
            at++;
            if (step.contains("theirs"))
                host.emplace(weatherFrom(length, step["theirs"]));
            const Json& passes = step["passes"];
            for (std::size_t i = 0; i < 2; i++) {
                Weather& w = i == 0 ? *host : guest;
                w.advance(step["seconds"]);
                w.sweep(passes[i][0], passes[i][1], passes[i][2], passes[i][3]);
            }
            lcd::net::RoomWeather said = lcd::net::roomWeather(host->told());
            // As the message is read: no deeper than this
            said.water = std::min(10.0, said.water);
            const Json& theirs = step["said"];
            CHECK(said.weather == theirs["conditions"]["weather"].get<std::string>());
            CHECK(said.timeOfDay == theirs["conditions"]["timeOfDay"].get<std::string>());
            CHECK(said.timePace == theirs["conditions"]["timeScale"].get<double>());
            CHECK(said.seed == theirs["conditions"]["seed"].get<double>());
            CHECK(said.rubber == theirs["conditions"]["surfacePreset"].get<std::string>());
            CHECK(said.rubberPace == theirs["conditions"]["surfaceTimeScale"].get<double>());
            CHECK(said.forecast == forecastOf(theirs["conditions"]));
            CHECK(said.hour == theirs["clockH"].get<double>());
            CHECK(said.seconds == theirs["weatherS"].get<double>());
            CHECK(said.cloud == theirs["cloud"].get<double>());
            CHECK(said.rain == theirs["rain"].get<double>());
            CHECK(said.water == theirs["waterMm"].get<double>());
            CHECK(said.trackTemperature == theirs["trackTempC"].get<double>());
            CHECK(said.lineWater == theirs["lineWater"].get<std::vector<double>>());
            CHECK(guest.hear(lcd::net::weatherOf(said)) == step["restarted"].get<bool>());
            check(guest, step["after"]);
        }
    }
}

TEST_CASE("an hour or a rubber of its own is told by the nearest name") {
    const Weather w(4000.0, {.kind = lcd::WeatherKind::Clear, .hour = 13.4, .rubber = 0.7});
    CHECK(lcd::net::roomWeather(w.told()).timeOfDay == "midday");
    CHECK(lcd::net::roomWeather(w.told()).rubber == "natural");
}

TEST_CASE("a guest's weather begins as its host's, and midnight is no day away") {
    for (const char* hour : {"dawn", "midday", "night"}) {
        const Weather w(4000.0, {.kind = lcd::WeatherKind::LightRain,
                                 .hour = lcd::hourOf(hour).value(),
                                 .pace = 60.0,
                                 .seed = 77,
                                 .rubber = lcd::rubberOf("green").value(),
                                 .rubberPace = 5.0});
        const Weather::Told heard = lcd::net::weatherOf(lcd::net::roomWeather(w.told()));
        CHECK(heard.start == w.told().start);
        // Said by nobody, it is as it always was
        lcd::net::RoomWeather old = lcd::net::roomWeather(w.told());
        old.rubber.reset();
        old.rubberPace.reset();
        CHECK(lcd::net::weatherOf(old).start.rubber == Weather::Start{}.rubber);
        CHECK(lcd::net::weatherOf(old).start.rubberPace == Weather::Start{}.rubberPace);
    }
    Weather late(4000.0, {.kind = lcd::WeatherKind::Clear, .hour = 23.5});
    Weather::Told other = late.told();
    other.hour = 0.5;
    CHECK_FALSE(late.hear(other));
    CHECK(late.told().hour == 0.0);
    other.hour = 23.0;
    CHECK_FALSE(late.hear(other));
    CHECK(late.told().hour == 23.5);
}

} // namespace room_weather_test
