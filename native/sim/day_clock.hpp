#pragma once

#include <array>
#include <optional>
#include <string_view>

/// The hour on the circuit, and what comes with it: where the sun stands and how warm the air and the road
/// are (from the web's `sim/weather.ts`; its weather is `Weather`). Hours are from 0 to 24, temperatures °C,
/// and clouds, rain and wetness go from 0 to 1.

namespace lcd {

struct SunPlace {
    /// Degrees over the horizon, under it by night
    double elevation = 0.0;
    /// Degrees from the world's +z towards +x
    double azimuth = 0.0;
};
/// Every circuit has the same sky, a little south of the equator
SunPlace sunAt(double hour);

/// Degrees: where that is on the globe, and where north lies there, from the world's +z towards +x
inline constexpr double kLatitude = -2.0;
double northAzimuth();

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

} // namespace lcd
