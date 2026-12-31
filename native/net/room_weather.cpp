#include "net/room_weather.hpp"

#include "sim/day_clock.hpp"
#include "sim/road_rubber.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::net {

RoomWeather roomWeather(const Weather::Told& weather) {
    const Weather::Start& start = weather.start;
    const auto apart = [&](const TimeOfDay& day) { return std::abs(day.hour - start.hour); };
    const auto rubber = [&](const RubberStart& one) { return std::abs(one.level - start.rubber); };
    return {.weather = std::string(kWeatherNames[static_cast<std::size_t>(start.kind)]),
            .timeOfDay = std::string(std::ranges::min_element(timesOfDay(), {}, apart)->id),
            .timePace = start.pace,
            .seed = start.seed,
            .forecast = start.forecast,
            .forecastSeconds = start.forecastSeconds,
            .rubber = std::string(std::ranges::min_element(kRubberStarts, {}, rubber)->id),
            .rubberPace = start.rubberPace,
            .hour = weather.hour,
            .seconds = weather.passed,
            .cloud = weather.cloud,
            .rain = weather.rain,
            .water = weather.water,
            .trackTemperature = weather.road,
            .lineWater = weather.onLine};
}

Weather::Told weatherOf(const RoomWeather& weather) {
    const auto kind = std::ranges::find(kWeatherNames, weather.weather);
    Weather::Start start;
    if (kind != kWeatherNames.end())
        start.kind = static_cast<WeatherKind>(kind - kWeatherNames.begin());
    start.hour = hourOf(weather.timeOfDay).value_or(start.hour);
    start.pace = weather.timePace;
    start.seed = weather.seed;
    start.forecast = weather.forecast;
    start.forecastSeconds = weather.forecastSeconds.value_or(start.forecastSeconds);
    start.rubber = rubberOf(weather.rubber.value_or("")).value_or(start.rubber);
    start.rubberPace = weather.rubberPace.value_or(start.rubberPace);
    return {.start = std::move(start),
            .hour = weather.hour,
            .passed = weather.seconds,
            .cloud = weather.cloud,
            .rain = weather.rain,
            .water = weather.water,
            .road = weather.trackTemperature,
            .onLine = weather.lineWater};
}

} // namespace lcd::net
