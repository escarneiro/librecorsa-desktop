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

/// From 0 to 1, by a seed
double chance(double seed, double k) {
    const double x = js::sin(seed * 127.1 + k * 311.7) * 43758.5453;
    return x - std::floor(x);
}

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
                                     2.0 * std::numbers::pi * chance(seed, static_cast<double>(i)));
    const double lean = (chance(seed, 7.0) - 0.5) * 0.3;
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
                .wind = js::round(10.0 + 24.0 * chance(seed, 21.0)),
                .from = std::fmod(std::floor(chance(seed, 31.0) * 8.0), 8.0)};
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
    : length_(js::max(100.0, length)), start_(start), hour_(start.hour) {
    const SkyState sky = stateOf(start.kind, start.seed);
    cloud_ = sky.cloud;
    rain_ = sky.rain;
    water_ = sky.water;
    onLine_.fill(sky.onLine);
    air_ = airTemperature(hour_, cloud_, rain_);
    road_ = roadTemperature(hour_, cloud_, rain_, wetness(water_));
    const double bearing = sky.from * 45.0 * kDegree;
    wind_ = {(sky.wind / 3.6) * js::sin(bearing), 0.0, (sky.wind / 3.6) * js::cos(bearing)};
}

void Weather::advance(double seconds) {
    if (!(seconds > 0.0) || !std::isfinite(seconds))
        return;
    const double passed = seconds * js::max(1.0, start_.pace);
    passed_ += passed;
    if (start_.pace > 0.0)
        hour_ = std::fmod(std::fmod(hour_ + (seconds * start_.pace) / 3600.0, 24.0) + 24.0, 24.0);
    if (start_.kind == WeatherKind::Dynamic) {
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
                                       (1.0 - 0.8 * rain_)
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

    air_ = airTemperature(hour_, cloud_, rain_);
    road_ += (roadTemperature(hour_, cloud_, rain_, wetness(water_)) - road_) *
             (1.0 - js::exp(-passed / kRoadSeconds));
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

WeatherNow weatherNow(const Weather& weather) {
    return {weather.hour(),  weather.cloud(),     weather.rain(),
            weather.water(), weather.lineWater(), weather.wind()};
}

} // namespace lcd
