#include "sim/forecast.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace lcd {
namespace {

constexpr double kDegree = std::numbers::pi / 180.0;
/// How suddenly one sky gives way to the next
constexpr double kPower = 1.35;

double rainOf(const ForecastNode& node, std::size_t index, double seed) {
    const SkyCover& sky = kSkyCovers[node.sky];
    const double likely = js::min(1.0, js::max(0.0, node.rainChance / 100.0));
    if (likely <= 0.0 || sky.rain <= 0.0)
        return 0.0;
    if (likely >= 0.99)
        return sky.rain;
    const double roll = weatherChance(seed, static_cast<double>(101 + index * 17));
    return roll <= likely ? sky.rain * (0.65 + 0.35 * (likely - roll) / js::max(0.05, likely)) : 0.0;
}

} // namespace

double weatherChance(double seed, double k) {
    const double x = js::sin(seed * 127.1 + k * 311.7) * 43758.5453;
    return x - std::floor(x);
}

std::optional<std::size_t> skyCoverOf(std::string_view id) {
    const auto found = std::ranges::find(kSkyCovers, id, &SkyCover::id);
    if (found == kSkyCovers.end())
        return std::nullopt;
    return static_cast<std::size_t>(found - kSkyCovers.begin());
}

std::size_t nearestSkyCover(double cloud, double rain) {
    std::size_t nearest = 0;
    double least = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < kSkyCovers.size(); i++) {
        const double clouds = kSkyCovers[i].cloud - cloud;
        const double rains = kSkyCovers[i].rain - rain;
        const double off = clouds * clouds + 4.0 * (rains * rains);
        if (off < least) {
            least = off;
            nearest = i;
        }
    }
    return nearest;
}

ForecastNow forecastAt(const Forecast& nodes, double through, double seed) {
    if (nodes.empty())
        return {.wind = {8.0 / 3.6, 0.0, 0.0}};
    const std::size_t last = nodes.size() - 1;
    const double at = js::min(1.0, js::max(0.0, std::isfinite(through) ? through : 0.0)) *
                      static_cast<double>(std::max<std::size_t>(1, last));
    const std::size_t i0 = std::min(last, static_cast<std::size_t>(std::floor(at)));
    const std::size_t i1 = std::min(last, i0 + 1);
    const double part = at - static_cast<double>(i0);
    const double t = part < 0.5 ? 0.5 * js::pow(2.0 * part, kPower)
                                : 1.0 - 0.5 * js::pow(2.0 * (1.0 - part), kPower);
    const ForecastNode& a = nodes[i0];
    const ForecastNode& b = nodes[i1];
    const auto between = [t](double from, double to) { return from + (to - from) * t; };

    ForecastNow out;
    out.cloud = js::min(1.0, js::max(0.0, between(kSkyCovers[a.sky].cloud, kSkyCovers[b.sky].cloud)));
    out.rain = js::min(1.0, js::max(0.0, between(rainOf(a, i0, seed), rainOf(b, i1, seed))));
    out.air = between(a.air, b.air);
    out.humidity = js::min(100.0, js::max(0.0, between(a.humidity, b.humidity)));
    const double speed = between(a.wind, b.wind);
    out.windSpeed = js::max(0.0, speed);
    const double from = (a.windFrom % 8) * 45 * kDegree;
    const double to = (b.windFrom % 8) * 45 * kDegree;
    const double x = (1.0 - t) * js::sin(from) + t * js::sin(to);
    const double z = (1.0 - t) * js::cos(from) + t * js::cos(to);
    const double bearing = std::fmod(std::fmod(js::atan2(x, z) / kDegree, 360.0) + 360.0, 360.0);
    out.wind = {(speed / 3.6) * js::sin(bearing * kDegree), 0.0, (speed / 3.6) * js::cos(bearing * kDegree)};
    return out;
}

} // namespace lcd
