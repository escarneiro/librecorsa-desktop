#include "sim/day_clock.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kRadians = std::numbers::pi / 180.0;
/// Of the sun (degrees)
constexpr double kDeclination = 12.0;
/// Where the sun stands at the golden hour (degrees)
constexpr double kGoldenElevation = 14.0;
constexpr double kGoldenAzimuth = 127.0;

// The air and the road at the golden hour, and how far the air's goes up and down in a day
constexpr double kGoldenAir = 27.0;
constexpr double kGoldenRoad = 41.0;
constexpr double kAirSwing = 5.0;

/// Degrees over the horizon, and from north towards east
struct Compass {
    double elevation;
    double bearing;
};

Compass compassAt(double hour) {
    const double latitude = kLatitude * kRadians;
    const double declination = kDeclination * kRadians;
    const double turn = (hour - 12.0) * 15.0 * kRadians;
    const double height =
        js::sin(latitude) * js::sin(declination) + js::cos(latitude) * js::cos(declination) * js::cos(turn);
    const double elevation = js::asin(js::max(-1.0, js::min(1.0, height)));
    const double bearing = js::atan2(-js::sin(turn) * js::cos(declination),
                                     js::cos(latitude) * js::sin(declination) -
                                         js::sin(latitude) * js::cos(declination) * js::cos(turn));
    return {elevation / kRadians, std::fmod(std::fmod(bearing / kRadians, 360.0) + 360.0, 360.0)};
}

/// The afternoon's hour at which the sun is as low as that
double findGoldenHour() {
    double early = 12.5;
    double late = 18.5;
    for (int i = 0; i < 60; i++) {
        const double middle = 0.5 * (early + late);
        (compassAt(middle).elevation > kGoldenElevation ? early : late) = middle;
    }
    return 0.5 * (early + late);
}

double goldenHour() {
    static const double hour = findGoldenHour();
    return hour;
}

/// Warmest at three in the afternoon: from -1 to 1
double airThroughDay(double hour) {
    return js::cos((2.0 * std::numbers::pi * (hour - 15.0)) / 24.0);
}

/// How the sun heats the road, from seven to twenty
double roadThroughDay(double hour) {
    return js::pow(js::max(0.0, js::sin((std::numbers::pi * (hour - 7.0)) / 13.0)), 1.2);
}

} // namespace

double northAzimuth() {
    static const double north = kGoldenAzimuth + compassAt(goldenHour()).bearing;
    return north;
}

SunPlace sunAt(double hour) {
    const Compass at = compassAt(hour);
    return {at.elevation, std::fmod(std::fmod(northAzimuth() - at.bearing, 360.0) + 360.0, 360.0)};
}

const std::array<TimeOfDay, 8>& timesOfDay() {
    static const std::array<TimeOfDay, 8> times{{{"dawn", 6.3},
                                                 {"morning", 9.0},
                                                 {"noon", 12.0},
                                                 {"midday", 14.0},
                                                 {"afternoon", 15.0},
                                                 {"golden_hour", goldenHour()},
                                                 {"dusk", 17.95},
                                                 {"night", 21.5}}};
    return times;
}

std::optional<double> hourOf(std::string_view id) {
    for (const TimeOfDay& time : timesOfDay())
        if (time.id == id)
            return time.hour;
    return std::nullopt;
}

double airTemperature(double hour, double cloud, double rain) {
    static const double mean = kGoldenAir - kAirSwing * airThroughDay(goldenHour());
    return mean + kAirSwing * (1.0 - 0.6 * cloud) * airThroughDay(hour) - 2.5 * rain;
}

double roadTemperature(double hour, double cloud, double rain, double wetness) {
    static const double sun = (kGoldenRoad - kGoldenAir) / roadThroughDay(goldenHour());
    return airTemperature(hour, cloud, rain) + 1.0 +
           (sun * roadThroughDay(hour) * (1.0 - 0.8 * cloud) - 1.0) * (1.0 - 0.85 * wetness);
}

} // namespace lcd
