#pragma once

#include <array>
#include <optional>
#include <string_view>

/// The hour on the circuit, and what comes with it: where the sun stands and how warm the air and the road
/// are (the web's `sim/weather.ts`, but for its weather). Hours are from 0 to 24, temperatures °C.
///
/// Clouds, rain and wetness go from 0 to 1. Nothing brings them yet: they come with the weather, in
/// milestone 8.

namespace lcd {

struct SunPlace {
    /// Degrees over the horizon, under it by night
    double elevation = 0.0;
    /// Degrees from the world's +z towards +x
    double azimuth = 0.0;
};
/// Every circuit has the same sky, a little south of the equator
SunPlace sunAt(double hour);

/// The times of day to choose from, by the web's names
struct TimeOfDay {
    std::string_view id;
    double hour;
};
const std::array<TimeOfDay, 8>& timesOfDay();
/// None for no such name
std::optional<double> hourOf(std::string_view id);

double airTemperature(double hour, double cloud = 0.0, double rain = 0.0);
/// What the road's settles at
double roadTemperature(double hour, double cloud = 0.0, double rain = 0.0, double wetness = 0.0);

/// The hour as it goes on during a drive, under a clear sky
class DayClock {
public:
    /// @param pace hours on the circuit for each real one; 0 for an hour that stays
    explicit DayClock(double hour, double pace = 0.0);

    void advance(double seconds);
    double hour() const { return hour_; }
    double air() const { return airTemperature(hour_); }
    /// Follows the hour slowly
    double road() const { return road_; }

private:
    double hour_;
    double pace_;
    double road_;
};

} // namespace lcd
