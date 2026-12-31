#pragma once

#include "core/vector3.hpp"
#include "sim/forecast.hpp"
#include "sim/road_rubber.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

/// A session's weather and what it does to the road (the web's `sim/weather.ts`): the hour, clouds, rain,
/// wind, the air's and the road's temperatures, and the water on the road, which rain brings and which runs
/// off, dries and is swept off the racing line by the cars; and the rubber there, which rain washes off. All of
/// it follows from what the session starts with.
///
/// Clouds, rain and wetness go from 0 to 1, water is in mm, temperatures in °C.

namespace lcd {

/// Dynamic changes as it goes, the others stay
enum class WeatherKind { Clear, Overcast, LightRain, HeavyRain, Drying, Dynamic };
/// By the web's names, in the order of the kinds
inline constexpr std::array<std::string_view, 6> kWeatherNames{"clear",      "overcast", "light_rain",
                                                               "heavy_rain", "drying",   "dynamic"};
/// None for no such name
std::optional<WeatherKind> weatherOf(std::string_view name);

/// How much more or less water than elsewhere stands at a place of the road, from 0.55 to 1.55: more on the
/// low side of a banking, in the gutters and hollows, less on a climb
/// @param lateral metres right of the centreline
/// @param banking degrees, + with the right side lower
/// @param slope percent
double puddleShare(double s, double lateral, double banking, double slope, double halfWidth);

class Weather {
public:
    /// The line dries by itself in each part of the lap
    static constexpr std::size_t kParts = 64;

    struct Start {
        WeatherKind kind = WeatherKind::Clear;
        double hour = 14.0;
        /// Hours on the circuit for each real one; 0 for an hour that stays. The weather goes on in real time
        /// then.
        double pace = 0.0;
        /// Of dynamic weather
        double seed = 1.0;
        /// Of the player's own, in place of the kind's changes
        Forecast forecast{};
        /// How long that takes (s of the weather)
        double forecastSeconds = kForecastSeconds;
        /// On the road at the start, and how fast that changes (`RoadRubber`)
        double rubber = kUsualRubber;
        double rubberPace = 1.0;

        bool operator==(const Start&) const = default;
    };
    /// How it is somewhere, for another computer to follow (the web's `WeatherSyncState`)
    struct Told {
        Start start{};
        double hour = 14.0;
        double passed = 0.0;
        double cloud = 0.0;
        double rain = 0.0;
        double water = 0.0;
        double road = 0.0;
        /// Of `water`, on the racing line; empty if not said
        std::vector<double> onLine{};
    };
    /// @param length the lap's, in metres
    Weather(double length, const Start& start);

    /// The rubber on the road, which the cars change
    RoadRubber rubber;

    Told told() const;
    /// As it is told
    Weather(double length, const Told& told);
    /// The same weather elsewhere (`applySync`). Another start restarts this one there; otherwise it goes
    /// half the way, so that nothing jumps
    /// @returns whether it restarted
    bool hear(const Told& other);

    /// As it began
    void restart();
    void advance(double seconds);
    /// A car passes and takes some of the racing line's water with it
    /// @param fromLine metres
    /// @param speed m/s
    void sweep(double s, double fromLine, double speed, double seconds);

    double hour() const { return hour_; }
    double cloud() const { return cloud_; }
    double rain() const { return rain_; }
    double air() const { return air_; }
    /// %
    double humidity() const { return humidity_; }
    /// Follows the hour and the weather slowly
    double road() const { return road_; }
    /// m/s, in the world
    const Vector3& wind() const { return wind_; }

    /// Away from the racing line
    double water() const { return water_; }
    /// On the line, over the whole lap
    double lineWater() const;
    /// @param line the racing line's place there, as `lateral`
    double waterAt(double s, double lateral, double line) const;

private:
    std::size_t part(double s) const;
    void near(const Told& other, double share);
    void follow(const ForecastNow& now);

    double length_;
    Start start_;
    double hour_;
    /// Seconds of weather since the start
    double passed_ = 0.0;
    double cloud_ = 0.0;
    double rain_ = 0.0;
    /// Times how fast the road dries
    double drying_ = 1.0;
    double air_ = 0.0;
    double humidity_ = 0.0;
    double road_ = 0.0;
    Vector3 wind_;
    double water_ = 0.0;
    /// Of `water_`, on the racing line
    std::array<double, kParts> onLine_{};
};

/// What each kind of weather brings through a session, for showing it: five moments
/// @param hour of the start
Forecast usualForecast(WeatherKind kind, double hour, double seed);

/// What there is to see of it at one moment
struct WeatherNow {
    double hour = 14.0;
    double cloud = 0.0;
    double rain = 0.0;
    // On the road, away from the racing line and on it
    double water = 0.0;
    double lineWater = 0.0;
    /// On the racing line, over the whole lap
    double rubber = kUsualRubber;
    Vector3 wind;
};
WeatherNow weatherNow(const Weather& weather);

} // namespace lcd
