#include "sim/weather.hpp"

#include "core/jsmath.hpp"
#include "sim/day_clock.hpp"
#include "sim/wet_tyre.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {
namespace {

constexpr double kDegree = std::numbers::pi / 180.0;

/// mm an hour in the heaviest rain; it goes with the square of the rain
constexpr double kMostRain = 12.0;
// How the water runs off (mm an hour)
constexpr double kRunOff = 2.0;
constexpr double kRunOffPower = 1.67;
/// Of the line's water, that a car takes with it as it passes
constexpr double kSwept = 0.045;
// Metres: how far off the line a car still sweeps it, and how wide the dry line is
constexpr double kSweptWidth = 2.4;
constexpr double kLineWidth = 2.1;
/// Seconds that the road takes to follow the air and the sun
constexpr double kRoadSeconds = 600.0;

struct SkyState {
    double cloud = 0.0;
    double rain = 0.0;
    double water = 0.0;
    /// Of the water, on the racing line
    double onLine = 1.0;
    // The wind at the start: km/h, and from which eighth of the compass
    double wind = 8.0;
    double from = 2.0;
};

struct Sky {
    double cloud;
    double rain;
};
/// Clouds in three slow waves, and rain when they are thick
Sky changingSky(double seed, double seconds) {
    constexpr std::array<double, 3> kPeriods{31.0 * 60.0, 17.0 * 60.0, 7.0 * 60.0};
    constexpr std::array<double, 3> kSizes{0.55, 0.3, 0.15};
    double waves = 0.0;
    for (std::size_t i = 0; i < 3; i++)
        waves += kSizes[i] * js::sin((2.0 * std::numbers::pi * seconds) / kPeriods[i] +
                                     2.0 * std::numbers::pi * weatherChance(seed, static_cast<double>(i)));
    const double lean = (weatherChance(seed, 7.0) - 0.5) * 0.3;
    const double cloud = js::min(1.0, js::max(0.0, 0.55 + lean + 0.75 * waves));
    return {cloud, js::pow(js::min(1.0, js::max(0.0, (cloud - 0.65) / 0.35)), 1.3)};
}

/// The water that steady rain keeps on the road
double standingWater(double rain) {
    const double falls = kMostRain * rain * rain;
    return falls > 0.0 ? js::pow(falls / kRunOff, 1.0 / kRunOffPower) : 0.0;
}

SkyState stateOf(WeatherKind kind, double seed) {
    switch (kind) {
    case WeatherKind::Clear:
        break;
    case WeatherKind::Overcast:
        return {.cloud = 0.85, .wind = 14.0, .from = 6.0};
    case WeatherKind::LightRain:
        return {.cloud = 0.9, .rain = 0.3, .water = 0.5, .wind = 18.0, .from = 5.0};
    case WeatherKind::HeavyRain:
        return {.cloud = 1.0, .rain = 0.85, .water = 2.4, .wind = 26.0, .from = 6.0};
    case WeatherKind::Drying:
        return {.cloud = 0.45, .water = 0.9, .onLine = 0.55, .wind = 16.0, .from = 3.0};
    case WeatherKind::Dynamic: {
        const Sky sky = changingSky(seed, 0.0);
        return {.cloud = sky.cloud,
                .rain = sky.rain,
                .water = standingWater(sky.rain),
                .wind = js::round(10.0 + 24.0 * weatherChance(seed, 21.0)),
                .from = std::fmod(std::floor(weatherChance(seed, 31.0) * 8.0), 8.0)};
    }
    }
    return {};
}

} // namespace

std::optional<WeatherKind> weatherOf(std::string_view name) {
    const auto found = std::ranges::find(kWeatherNames, name);
    if (found == kWeatherNames.end())
        return std::nullopt;
    return static_cast<WeatherKind>(found - kWeatherNames.begin());
}

double puddleShare(double s, double lateral, double banking, double slope, double halfWidth) {
    const double half = js::max(3.5, std::isfinite(halfWidth) ? halfWidth : 7.5);
    const double across = js::max(-1.2, js::min(1.2, lateral / half));
    const double banked = js::min(1.0, std::abs(banking) / 6.0);
    const double low = banking >= 0.0 ? 1.0 : -1.0;
    const double crossFall = 1.0 - 0.16 * banked + 0.22 * banked * js::max(-0.8, js::min(1.0, across * low));
    const double steep = std::abs(slope);
    const double runOff =
        steep > 2.2 ? 1.0 - 0.18 * js::min(1.0, (steep - 2.2) / 10.0) : 1.0 + 0.12 * (1.0 - steep / 2.2);
    const double edge = js::max(0.0, (std::abs(across) - 0.68) / 0.32);
    const double gutter = 0.26 * edge * edge;
    const double hollow = steep < 2.5 ? 0.18 * (1.0 - steep / 2.5) *
                                            js::max(0.0, js::sin(s * 0.037 + 1.1) * js::cos(lateral * 0.55))
                                      : 0.0;
    return js::min(1.55, js::max(0.55, crossFall * runOff + gutter + hollow));
}

Weather::Weather(double length, const Start& start)
    : rubber(length, start.rubber, start.rubberPace), length_(js::max(100.0, length)), start_(start),
      hour_(start.hour) {
    const SkyState sky = stateOf(start.kind, start.seed);
    if (start.forecast.size() >= 2) {
        const ForecastNow now = forecastAt(start.forecast, 0.0, start.seed);
        follow(now);
        // The water that the kind starts with, unless the first rain stands deeper
        const double stands = standingWater(rain_);
        const bool kinds = start.kind != WeatherKind::Dynamic && sky.water > stands;
        water_ = kinds ? sky.water : stands;
        onLine_.fill(kinds ? sky.onLine : 1.0);
        road_ = roadTemperature(hour_, cloud_, rain_, wetness(water_));
        return;
    }
    cloud_ = sky.cloud;
    rain_ = sky.rain;
    water_ = sky.water;
    onLine_.fill(sky.onLine);
    humidity_ = usualForecast(start.kind, start.hour, start.seed).front().humidity;
    air_ = airTemperature(hour_, cloud_, rain_);
    road_ = roadTemperature(hour_, cloud_, rain_, wetness(water_));
    const double bearing = sky.from * 45.0 * kDegree;
    wind_ = {(sky.wind / 3.6) * js::sin(bearing), 0.0, (sky.wind / 3.6) * js::cos(bearing)};
}

void Weather::follow(const ForecastNow& now) {
    cloud_ = now.cloud;
    rain_ = now.rain;
    air_ = now.air;
    humidity_ = now.humidity;
    wind_ = now.wind;
    drying_ = (1.35 - 0.7 * (now.humidity / 100.0)) * (0.85 + 0.012 * now.windSpeed);
}

Weather::Told Weather::told() const {
    Told out{.start = start_,
             .hour = hour_,
             .passed = passed_,
             .cloud = cloud_,
             .rain = rain_,
             .water = water_,
             .road = road_,
             .onLine = {}};
    for (const double share : onLine_)
        out.onLine.push_back(js::round(share * 100.0) / 100.0);
    return out;
}

Weather::Weather(double length, const Told& told) : Weather(length, told.start) {
    near(told, 1.0);
}

bool Weather::hear(const Told& other) {
    if (other.start == start_) {
        near(other, 0.5);
        return false;
    }
    *this = Weather(length_, other);
    return true;
}

void Weather::near(const Told& other, double share) {
    const auto towards = [share](double& own, double theirs) { own += (theirs - own) * share; };
    // Over midnight the short way
    double hours = other.hour - hour_;
    hours -= 24.0 * js::round(hours / 24.0);
    hour_ = std::fmod(std::fmod(hour_ + hours * share, 24.0) + 24.0, 24.0);
    towards(passed_, other.passed);
    towards(cloud_, other.cloud);
    towards(rain_, other.rain);
    towards(water_, other.water);
    towards(road_, other.road);
    // Each computer sweeps the line with the cars it sees
    if (other.onLine.size() == onLine_.size())
        for (std::size_t i = 0; i < onLine_.size(); i++)
            towards(onLine_[i], other.onLine[i]);
}

void Weather::restart() {
    *this = Weather(length_, Start(start_));
}

void Weather::advance(double seconds) {
    if (!(seconds > 0.0) || !std::isfinite(seconds))
        return;
    const double passed = seconds * js::max(1.0, start_.pace);
    passed_ += passed;
    if (start_.pace > 0.0)
        hour_ = std::fmod(std::fmod(hour_ + (seconds * start_.pace) / 3600.0, 24.0) + 24.0, 24.0);
    const bool foreseen = start_.forecast.size() >= 2;
    if (foreseen) {
        follow(forecastAt(start_.forecast,
                          js::min(1.0, passed_ / js::max(300.0, start_.forecastSeconds)), start_.seed));
    } else if (start_.kind == WeatherKind::Dynamic) {
        const Sky sky = changingSky(start_.seed, passed_);
        cloud_ = sky.cloud;
        rain_ = sky.rain;
    }

    // Rain in; run-off, and what the sun and the warm road dry, out (mm an hour)
    if (water_ > 0.0 || rain_ > 0.0) {
        const double falls = kMostRain * rain_ * rain_;
        const double runsOff = kRunOff * js::pow(js::max(0.0, water_), kRunOffPower);
        const double sun = js::max(0.0, js::sin(sunAt(hour_).elevation * kDegree));
        const double dries = water_ > 0.0
                                 ? (0.25 + 0.025 * js::max(0.0, road_ - 10.0) + 0.9 * sun * (1.0 - cloud_)) *
                                       (1.0 - 0.8 * rain_) * drying_
                                 : 0.0;
        water_ = js::max(0.0, water_ + ((falls - runsOff - dries) * passed) / 3600.0);
        if (rain_ > 0.0) {
            const double back = 1.0 - js::exp(-0.04 * rain_ * passed);
            for (double& share : onLine_)
                share += (1.0 - share) * back;
        }
    }
    if (water_ <= 0.0)
        onLine_.fill(1.0);

    if (!foreseen)
        air_ = airTemperature(hour_, cloud_, rain_);
    road_ += (roadTemperature(hour_, cloud_, rain_, wetness(water_)) - road_) *
             (1.0 - js::exp(-passed / kRoadSeconds));
    rubber.wash(rain_, seconds);
}

std::size_t Weather::part(double s) const {
    const double lap = std::fmod(std::fmod(s / length_, 1.0) + 1.0, 1.0);
    return std::min(kParts - 1, static_cast<std::size_t>(std::floor(lap * static_cast<double>(kParts))));
}

void Weather::sweep(double s, double fromLine, double speed, double seconds) {
    if (!(water_ > 0.0) || !std::isfinite(s) || !std::isfinite(fromLine) || !std::isfinite(speed) ||
        !std::isfinite(seconds) || seconds <= 0.0 || std::abs(fromLine) > kSweptWidth || speed < 5.0)
        return;
    const double metres = length_ / static_cast<double>(kParts);
    onLine_[part(s)] *= js::exp((-kSwept * js::min(speed, 80.0) * seconds) / metres);
}

double Weather::lineWater() const {
    double sum = 0.0;
    for (const double share : onLine_)
        sum += share;
    return (water_ * sum) / static_cast<double>(kParts);
}

double Weather::waterAt(double s, double lateral, double line) const {
    if (!(water_ > 0.0))
        return 0.0;
    if (!std::isfinite(s) || !std::isfinite(lateral) || !std::isfinite(line))
        return water_;
    const double away = lateral - line;
    const double near = js::exp(-(away * away) / (2.0 * kLineWidth * kLineWidth));
    return water_ * (1.0 - near * (1.0 - onLine_[part(s)]));
}

Forecast usualForecast(WeatherKind kind, double hour, double seed) {
    const auto node = [hour](std::string_view id, double chance, double humidity, double wind, int from) {
        const std::size_t sky = skyCoverOf(id).value_or(0);
        const double air = js::round(airTemperature(hour, kSkyCovers[sky].cloud, kSkyCovers[sky].rain));
        return ForecastNode{sky, chance, air, humidity, wind, from};
    };
    switch (kind) {
    case WeatherKind::Clear:
        break;
    case WeatherKind::Overcast:
        return {node("mostly_cloudy", 10, 65, 14, 6), node("overcast", 15, 70, 16, 6),
                node("overcast", 20, 72, 18, 6), node("overcast", 15, 70, 15, 6),
                node("mostly_cloudy", 10, 66, 13, 6)};
    case WeatherKind::LightRain:
        return {node("overcast_light_rain", 85, 86, 18, 5), node("cloudy_light_rain", 80, 84, 20, 5),
                node("overcast_light_rain", 90, 88, 22, 5), node("cloudy_light_rain", 75, 83, 18, 5),
                node("cloudy_drizzle", 65, 80, 15, 5)};
    case WeatherKind::HeavyRain:
        return {node("overcast_rain", 95, 92, 26, 6), node("overcast_heavy_rain", 100, 96, 32, 6),
                node("overcast_storm", 100, 98, 38, 7), node("overcast_heavy_rain", 100, 96, 30, 6),
                node("overcast_rain", 90, 92, 24, 6)};
    case WeatherKind::Drying:
        return {node("overcast", 10, 78, 16, 3), node("mostly_cloudy", 5, 68, 18, 3),
                node("partially_cloudy", 0, 58, 16, 3), node("light_clouds", 0, 50, 14, 3),
                node("clear", 0, 45, 12, 3)};
    case WeatherKind::Dynamic: {
        Forecast out;
        for (int i = 0; i < 5; i++) {
            const Sky at = changingSky(seed, 0.25 * i * kForecastSeconds);
            const SkyCover& sky = kSkyCovers[nearestSkyCover(at.cloud, at.rain)];
            out.push_back(node(sky.id, sky.rainChance, sky.humidity,
                               js::round(10.0 + 24.0 * weatherChance(seed, i + 21)),
                               static_cast<int>(std::floor(weatherChance(seed, i + 31) * 8.0)) % 8));
        }
        return out;
    }
    }
    return {node("clear", 0, 45, 8, 2), node("clear", 0, 45, 9, 2), node("light_clouds", 0, 48, 10, 2),
            node("clear", 0, 46, 9, 2), node("clear", 0, 45, 8, 2)};
}

WeatherNow weatherNow(const Weather& weather) {
    return {weather.hour(),  weather.cloud(),     weather.rain(),
            weather.water(), weather.lineWater(), weather.rubber.onLine(), weather.wind()};
}

} // namespace lcd
