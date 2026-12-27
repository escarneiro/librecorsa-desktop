#pragma once

#include "core/vector3.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

/// How the weather is to change through a session: a few moments, and what lies between them (the web's weather
/// nodes in `sim/weather.ts`). Clouds and rain go from 0 to 1.

namespace lcd {

struct SkyCover {
    /// The web's
    std::string_view id;
    std::string_view label;
    double cloud;
    double rain;
    // %
    double rainChance;
    double humidity;
};
/// From a clear sky to a storm
inline constexpr std::array<SkyCover, 11> kSkyCovers{
    {{"clear", "Clear", 0.0, 0.0, 0, 45},
     {"light_clouds", "Light Clouds", 0.22, 0.0, 0, 50},
     {"partially_cloudy", "Partially Cloudy", 0.45, 0.0, 5, 55},
     {"mostly_cloudy", "Mostly Cloudy", 0.7, 0.0, 15, 62},
     {"overcast", "Overcast", 0.85, 0.0, 25, 70},
     {"cloudy_drizzle", "Cloudy & Drizzle", 0.78, 0.15, 60, 78},
     {"cloudy_light_rain", "Cloudy & Light Rain", 0.85, 0.28, 75, 84},
     {"overcast_light_rain", "Overcast & Light Rain", 0.92, 0.35, 85, 88},
     {"overcast_rain", "Overcast & Rain", 0.96, 0.58, 95, 92},
     {"overcast_heavy_rain", "Overcast & Heavy Rain", 1.0, 0.85, 100, 96},
     {"overcast_storm", "Overcast & Storm", 1.0, 1.0, 100, 99}}};
/// Of `kSkyCovers`. None for no such name
std::optional<std::size_t> skyCoverOf(std::string_view id);
/// The one most like that
std::size_t nearestSkyCover(double cloud, double rain);

/// One moment of a forecast
struct ForecastNode {
    /// Of `kSkyCovers`
    std::size_t sky = 0;
    /// %
    double rainChance = 0.0;
    /// °C
    double air = 27.0;
    /// %
    double humidity = 45.0;
    /// km/h, and from which eighth of the compass, from north by the east
    double wind = 10.0;
    int windFrom = 2;

    bool operator==(const ForecastNode&) const = default;
};
/// Evenly through the session, from its start to its end. Fewer than two are none
using Forecast = std::vector<ForecastNode>;
/// So many at most are read from the settings
inline constexpr std::size_t kMostForecastNodes = 8;

/// Of a session (s of the weather's own time)
inline constexpr double kForecastSeconds = 1800.0;

struct ForecastNow {
    double cloud = 0.0;
    double rain = 0.0;
    double air = 27.0;
    double humidity = 45.0;
    /// km/h, and the same as it blows in the world (m/s)
    double windSpeed = 8.0;
    Vector3 wind;
};
/// @param through the session, from 0 to 1
/// @param seed whether the rain comes that has only a chance
ForecastNow forecastAt(const Forecast& nodes, double through, double seed);

/// From 0 to 1, always the same for a seed and a number
double weatherChance(double seed, double k);

} // namespace lcd
