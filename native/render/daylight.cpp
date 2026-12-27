#include "render/daylight.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

namespace lcd {

namespace {

struct Colour {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

double linear(std::uint32_t part) {
    const double c = part / 255.0;
    return c < 0.04045 ? c * 0.0773993808 : js::pow(c * 0.9478672986 + 0.0521327014, 2.4);
}

/// From a screen's, 0xrrggbb
Colour hex(std::uint32_t c) {
    return {linear(c >> 16U & 255U), linear(c >> 8U & 255U), linear(c & 255U)};
}

Colour mixed(const Colour& a, const Colour& b, double t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

double luminance(const Colour& c) {
    return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
}

/// As bright as another
Colour asBright(const Colour& c, const Colour& as) {
    const double have = luminance(c);
    if (!(have > 1e-6))
        return as;
    const double by = luminance(as) / have;
    return {c.r * by, c.g * by, c.b * by};
}

std::array<float, 4> packed(const Colour& c, double by, double fourth = 0.0) {
    return {static_cast<float>(c.r * by), static_cast<float>(c.g * by), static_cast<float>(c.b * by),
            static_cast<float>(fourth)};
}

// Curves by how high the sun is (degrees): straight between their points, flat past them
struct Level {
    double elevation;
    double value;
};
struct Tone {
    double elevation;
    std::uint32_t colour;
};

/// The pair of points around x, and how far between them
template <class Point> struct Between {
    const Point* from;
    const Point* to;
    double share;
};
template <class Point> Between<Point> around(std::span<const Point> points, double x) {
    if (x <= points.front().elevation)
        return {&points.front(), &points.front(), 0.0};
    for (std::size_t i = 1; i < points.size(); i++)
        if (x <= points[i].elevation) {
            const Point& from = points[i - 1];
            return {&from, &points[i], (x - from.elevation) / (points[i].elevation - from.elevation)};
        }
    return {&points.back(), &points.back(), 0.0};
}
double at(std::span<const Level> curve, double x) {
    const auto [from, to, share] = around(curve, x);
    return from->value + (to->value - from->value) * share;
}
Colour at(std::span<const Tone> curve, double x) {
    const auto [from, to, share] = around(curve, x);
    return mixed(hex(from->colour), hex(to->colour), share);
}

constexpr std::array kSunColour{Tone{-18, 0x7692c8}, Tone{-6, 0x8088b2}, Tone{-2, 0xff6a2a},
                                Tone{4, 0xffa262},   Tone{14, 0xffebd6}, Tone{35, 0xfff4e8},
                                Tone{70, 0xfff8f2}};
constexpr std::array kSunStrength{Level{-18, 0.72}, Level{-6, 0.35}, Level{-3, 0.18}, Level{1, 0.8},
                                  Level{6, 3.0},    Level{14, 5.0},  Level{35, 5.8},  Level{70, 6.2}};
constexpr std::array kFillStrength{Level{-18, 0.22}, Level{-8, 0.20}, Level{-3, 0.15}, Level{4, 0.1},
                                   Level{14, 0.13},  Level{40, 0.17}, Level{70, 0.19}};
constexpr std::array kHazeColour{Tone{-18, 0x0b1224}, Tone{-8, 0x1a2138}, Tone{-3, 0x5e5468},
                                 Tone{4, 0xd49c7c},   Tone{14, 0xe8c6a0}, Tone{35, 0xd8dade},
                                 Tone{70, 0xc8d4e2}};
constexpr std::array kSurroundings{Level{-18, 0.36}, Level{-8, 0.36}, Level{-3, 0.42},
                                   Level{4, 0.7},    Level{14, 1.0},  Level{70, 1.1}};
constexpr std::array kExposure{Level{-18, 1.85}, Level{-8, 1.72}, Level{-3, 1.55}, Level{4, 1.32},
                               Level{14, 1.15},  Level{35, 1.08}, Level{70, 1.05}};
/// Of a clear sky, for the light from above
constexpr std::array kSkyColour{Tone{-2, 0x8a8fc4}, Tone{4, 0x9fb0dc}, Tone{14, 0x93b4e6}, Tone{35, 0x7fa8ec},
                                Tone{70, 0x6f9ff0}};

constexpr std::uint32_t kOvercastSun = 0xe6e8ea;
constexpr std::uint32_t kOvercastHaze = 0xb2b6ba;
constexpr std::uint32_t kRainHaze = 0x8c9297;
// The light from above and from below: by day, under clouds or on wet ground, at night
constexpr std::array<std::uint32_t, 3> kAbove{0xc4d8ee, 0xc6cad0, 0x263a62};
constexpr std::array<std::uint32_t, 3> kBelow{0x6b6a3a, 0x4c4c40, 0x121824};
/// Under a clear sky, some of the light from below has this
constexpr std::uint32_t kSkylitGround = 0x8a7a5c;
/// The ground around as a car reflects it: tarmac and grass
constexpr std::uint32_t kGround = 0x3a3833;

constexpr double kHazeStrength = 0.00035;
/// The moon's height (degrees). It stands across from the sun
constexpr double kMoon = 35.0;

using Direction = std::array<double, 3>;

Direction towards(double elevation, double azimuth) {
    constexpr double radians = std::numbers::pi / 180.0;
    const double down = (90.0 - elevation) * radians;
    const double flat = js::sin(down);
    return {flat * js::sin(azimuth * radians), js::cos(down), flat * js::cos(azimuth * radians)};
}

/// Of the sun's light, which never comes from under the horizon, and then the moon's
Direction towardsLight(const SkyMoment& m) {
    const double moon = smoothStep(-m.elevation, 2.0, 6.0);
    const Direction day = towards(js::max(1.0, m.elevation), m.azimuth);
    if (moon <= 0.0)
        return day;
    const Direction night = towards(kMoon, std::fmod(m.azimuth + 180.0, 360.0));
    if (moon >= 1.0)
        return night;
    Direction out{};
    double size = 0.0;
    for (std::size_t i = 0; i < 3; i++) {
        out[i] = day[i] + (night[i] - day[i]) * moon;
        size += out[i] * out[i];
    }
    for (double& part : out)
        part /= std::sqrt(size);
    return out;
}

std::array<float, 4> packed(const Direction& d, double fourth) {
    return {static_cast<float>(d[0]), static_cast<float>(d[1]), static_cast<float>(d[2]),
            static_cast<float>(fourth)};
}

SkyLook skyLook(const SkyMoment& m, double night) {
    SkyLook out{};
    out.toSun = packed(towards(m.elevation, m.azimuth), 0.15 * (1.0 - 0.35 * m.rain) * (1.0 - 0.94 * night));
    out.turbidity = static_cast<float>(2.8 + 6.0 * m.cloud);
    out.rayleigh = static_cast<float>(1.8 * (1.0 - 0.5 * m.cloud));
    out.night = static_cast<float>(night * (1.0 - 0.4 * m.rain));
    out.stars = static_cast<float>(starShare(m));
    out.veil = static_cast<float>(js::min(0.95, 1.1 * m.rain));
    out.cover = m.cloud < 0.02 ? 0.0F : static_cast<float>(m.cloud);
    out.density = static_cast<float>(0.4 + 0.45 * m.cloud + 0.15 * m.rain);
    return out;
}

} // namespace

double dayLevel(const SkyMoment& moment) {
    return clamp((moment.elevation + 3.0) / 17.0, 0.0, 1.0) * (1.0 - 0.4 * moment.cloud);
}

double nightShare(double elevation) {
    return js::min(1.0, js::max(0.0, (-elevation - 3.0) / 10.0));
}

double starShare(const SkyMoment& m) {
    const double night = nightShare(m.elevation);
    const double clear = 1.0 - clamp((m.cloud - 0.2) / 0.5, 0.0, 1.0);
    return night * night * clear * (1.0 - js::min(1.0, m.rain * 2.0));
}

std::array<float, 4> sunPlace(const SkyMoment& m) {
    return packed(towards(m.elevation, m.azimuth), 0.0);
}

SkyLight skyLight(const SkyMoment& m, bool throughAir) {
    const double e = m.elevation;
    const double night = nightShare(e);
    const double day = 1.0 - night;
    const double hazy = 1.0 - 0.9 * night;

    const Colour sun = mixed(at(kSunColour, e), hex(kOvercastSun), 0.6 * m.cloud * day);
    const double sunStrength = at(kSunStrength, e) * (1.0 - (0.88 - 0.38 * night) * js::pow(m.cloud, 1.5)) *
                               (1.0 - 0.75 * m.rain * day);

    Colour above = mixed(mixed(hex(kAbove[0]), hex(kAbove[1]), m.cloud), hex(kAbove[2]), night);
    Colour below = mixed(mixed(hex(kBelow[0]), hex(kBelow[1]), m.rain), hex(kBelow[2]), night);
    const double fill = at(kFillStrength, e) * (1.0 + 1.1 * m.cloud) + 0.18 * night * m.cloud;
    const double clear = 0.85 * smoothStep(e, -2.0, 6.0) * (1.0 - m.cloud) * day;
    if (clear > 0.0) {
        above = mixed(above, asBright(at(kSkyColour, e), above), clear);
        below = mixed(below, asBright(hex(kSkylitGround), below), 0.35 * clear * (1.0 - m.rain));
    }

    Colour haze = mixed(mixed(at(kHazeColour, e), hex(kOvercastHaze), 0.8 * m.cloud * hazy), hex(kRainHaze),
                        m.rain * hazy);
    const double surroundings = at(kSurroundings, e);
    double hazeLight = 1.0;
    if (m.cloud > 0.0 && e < 14.0)
        hazeLight = 1.0 - m.cloud * (1.0 - surroundings) * day;

    SkyLight out{};
    const Direction toLight = towardsLight(m);
    out.light.toSun = packed(toLight, 0.0);
    out.light.sun = packed(sun, sunStrength);
    out.light.fromAbove = packed(above, fill);
    out.light.fromBelow = packed(below, fill);
    out.light.haze = packed(haze, hazeLight,
                            kHazeStrength * (throughAir ? 0.28 : 1.0) + kHazeStrength * 1.2 * m.cloud +
                                0.0022 * js::pow(m.rain, 1.2));
    out.light.exposure = static_cast<float>(at(kExposure, e) * (1.0 + 0.3 * m.cloud));
    out.light.surroundings = static_cast<float>(surroundings * (1.0 - 0.25 * m.rain));
    out.sky = skyLook(m, night);

    // Lit as the circuit is, but by the sky at the least as much as by day
    const Colour ground = hex(kGround);
    const double height = towards(e, m.azimuth)[1];
    const double sky = js::max(fill, 0.6 * clamp((height + 0.08) / 0.22, 0.05, 1.0));
    const double square = sunStrength * js::max(toLight[1], 0.0);
    const Colour lit{ground.r * (sun.r * square + above.r * sky), ground.g * (sun.g * square + above.g * sky),
                     ground.b * (sun.b * square + above.b * sky)};
    out.ground = packed(lit, 1.0 / std::numbers::pi);
    return out;
}

bool SkyRenewal::due(const SkyMoment& now, double seconds, bool physical) {
    if (seconds_)
        *seconds_ += seconds;
    const double risen = std::abs(now.elevation - made_.elevation);
    const double clouded = std::abs(now.cloud - made_.cloud);
    const double rained = std::abs(now.rain - made_.rain);
    const bool moved =
        risen > 1.0 || std::abs(now.azimuth - made_.azimuth) > 2.0 || clouded > 0.05 || rained > 0.05;
    const bool jumped = risen > 8.0 || clouded > 0.3 || rained > 0.3;
    if (seconds_ && physical == physical_ && !(moved && (jumped || *seconds_ > 1.5)))
        return false;
    made_ = now;
    physical_ = physical;
    seconds_ = 0.0;
    return true;
}

} // namespace lcd
