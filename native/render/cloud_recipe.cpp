#include "render/cloud_recipe.hpp"

#include "core/jsmath.hpp"
#include "core/seeded_chance.hpp"
#include "sim/day_clock.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>

namespace lcd {

namespace {

constexpr double kLeastCoverage = 0.24;
constexpr double kMostCoverage = 0.38;
/// Between the lowest clouds and what counts as well under them (m)
constexpr double kUnder = 50.0;
/// Where the wind is measured for the clouds (m), how much stronger it is there, and the slowest that they
/// go (m/s)
constexpr double kDriftHeight = 1500.0;
constexpr double kWindAloft = 2.0;
constexpr double kLeastDrift = 2.5;
/// Brings the air's light to this scene's exposure, as in air_look.cpp
constexpr double kBrightness = 6.5;
constexpr std::array kNightGlow{0.026, 0.03, 0.042};

/// How much of the sky is covered when their shadows start to fade, as a closed deck's is the same
/// everywhere, and when they are gone: the web's physical-sky.ts for WebGPU, where alone its maps from the
/// sun are right
constexpr double kClosing = 0.65;
constexpr double kClosed = 0.85;

constexpr double kRadians = std::numbers::pi / 180.0;
constexpr double kLongitude = 30.1;
/// The globe's half axis at the equator (m), and how flat it is
constexpr double kEquator = 6378137.0;
constexpr double kPole = 6356752.3142451793;

using Way = std::array<double, 3>;

/// As the web's file has them: their last bits differ from core's
double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}
double share(double x) {
    return clamp(x, 0.0, 1.0);
}
double smooth(double from, double to, double x) {
    const double t = share((x - from) / (to - from));
    return t * t * (3.0 - 2.0 * t);
}

/// One of these, by how likely each is
template <class T> struct Odds {
    T kind;
    double weight;
};
template <class T, std::size_t N> T drawn(double chance, const std::array<Odds<T>, N>& odds) {
    double total = 0.0;
    for (const Odds<T>& one : odds)
        total += one.weight;
    double left = chance * total;
    for (const Odds<T>& one : odds) {
        if (left < one.weight)
            return one.kind;
        left -= one.weight;
    }
    return odds.back().kind;
}

// Under a clear sky, a broken one and a grey one
using MidOdds = std::array<Odds<MidCloud>, 3>;
constexpr std::array kMidOdds{
    MidOdds{{{MidCloud::None, 0.6}, {MidCloud::Altocumulus, 0.4}, {MidCloud::Altostratus, 0.0}}},
    MidOdds{{{MidCloud::None, 0.3}, {MidCloud::Altocumulus, 0.45}, {MidCloud::Altostratus, 0.25}}},
    MidOdds{{{MidCloud::None, 0.2}, {MidCloud::Altocumulus, 0.3}, {MidCloud::Altostratus, 0.5}}}};
using HighOdds = std::array<Odds<HighCloud>, 4>;
constexpr std::array kHighOdds{HighOdds{{{HighCloud::None, 0.25},
                                         {HighCloud::Cirrus, 0.45},
                                         {HighCloud::Cirrocumulus, 0.15},
                                         {HighCloud::Cirrostratus, 0.15}}},
                               HighOdds{{{HighCloud::None, 0.3},
                                         {HighCloud::Cirrus, 0.4},
                                         {HighCloud::Cirrocumulus, 0.1},
                                         {HighCloud::Cirrostratus, 0.2}}},
                               HighOdds{{{HighCloud::None, 0.5},
                                         {HighCloud::Cirrus, 0.2},
                                         {HighCloud::Cirrocumulus, 0.0},
                                         {HighCloud::Cirrostratus, 0.3}}}};

/// What makes a layer show where its pattern is over 1 - cover, although all layers share one coverage
double exponentFor(double cover, double coverage, double filter) {
    const double threshold = clamp(1.0 - coverage / (1.0 - filter), 1e-3, 1.0 - 1e-3);
    const double target = clamp(1.0 - cover, 1e-3, 1.0 - 1e-3);
    return clamp(js::log(threshold) / js::log(target), 0.05, 40.0);
}

/// One with nothing to see in it is left out whole, so that nobody looks for clouds there
CloudLayer shown(const CloudLayer& layer) {
    return layer.density > 1e-5 && layer.height > 1.0 ? layer : CloudLayer{};
}

/// How far the deck has closed
double deckOf(const CloudRecipe& r, double cloud, double rain) {
    return js::max(smooth(r.deckOnset, js::min(1.0, r.deckOnset + 0.3), cloud), smooth(0.0, 0.25, rain));
}

/// They grow as the sky fills, and under a closed deck shrink to scraps
CloudLayer cumulus(const CloudRecipe& r, double cloud, double rain, double coverage, double deck) {
    const double clear = r.fairWeather > 0.0 ? 0.12 + 0.43 * r.fairWeather : 0.0;
    const double cover = lerp(clear, 0.9, smooth(0.0, 0.75, cloud));
    const double grown = share(r.growth * lerp(0.55, 1.25, smooth(0.15, 0.7, cloud)));
    const double filter = lerp(0.6, 0.45, deck);
    CloudLayer out;
    out.altitude = lerp(r.cumulusBase, 450.0, js::max(rain, 0.5 * deck));
    out.height = lerp(350.0, 3000.0, js::pow(grown, 1.4)) * lerp(1.0, 0.45, deck);
    out.density = cover > 0.01 ? lerp(0.2, 0.3, rain) : 0.0;
    out.exponent = exponentFor(cover, coverage, filter);
    out.filter = filter;
    out.shadow = true;
    return shown(out);
}

/// Thicker as the sky fills; the rain's deck hides it
CloudLayer middle(const CloudRecipe& r, double cloud, double rain, double coverage) {
    const double seen = 1.0 - smooth(0.3, 0.75, rain);
    CloudLayer out;
    out.altitude = r.midAltitude;
    out.height = r.midThickness;
    out.shadow = true;
    switch (r.mid) {
    case MidCloud::None:
        return {};
    case MidCloud::Altocumulus: {
        const double cover =
            clamp(lerp(0.25, 0.8, r.midAmount) * lerp(0.75, 1.15, smooth(0.1, 0.8, cloud)), 0.0, 0.95);
        out.density = lerp(0.08, 0.14, r.midAmount) * seen;
        out.filter = 0.5;
        out.exponent = exponentFor(cover, coverage, out.filter);
        out.bias = 0.45;
        break;
    }
    case MidCloud::Altostratus:
        out.density = lerp(0.025, 0.05, r.midAmount) * lerp(0.6, 2.2, smooth(0.2, 0.9, cloud)) * seen;
        out.shape = 0.35;
        out.detail = 0.5;
        out.exponent = exponentFor(lerp(0.85, 0.97, r.midAmount), coverage, out.filter);
        out.bias = 0.5;
        break;
    }
    return shown(out);
}

/// A closed deck hides it
CloudLayer high(const CloudRecipe& r, double coverage, double deck) {
    const double seen = 1.0 - smooth(0.6, 0.95, deck);
    CloudLayer out;
    out.altitude = r.highAltitude;
    switch (r.high) {
    case HighCloud::None:
        return {};
    case HighCloud::Cirrus:
        out.height = 450.0;
        out.density = lerp(0.003, 0.007, r.highAmount) * seen;
        out.shape = 0.4;
        out.detail = 0.0;
        out.filter = 0.5;
        out.exponent = exponentFor(lerp(0.35, 0.75, r.highAmount), coverage, out.filter);
        break;
    case HighCloud::Cirrostratus:
        out.height = 600.0;
        out.density = lerp(0.0016, 0.0032, r.highAmount) * seen;
        out.shape = 0.15;
        out.detail = 0.0;
        out.exponent = exponentFor(0.95, coverage, out.filter);
        out.bias = 0.5;
        break;
    case HighCloud::Cirrocumulus:
        out.height = 300.0;
        out.density = lerp(0.007, 0.012, r.highAmount) * seen;
        out.filter = 0.45;
        out.exponent = exponentFor(lerp(0.4, 0.7, r.highAmount), coverage, out.filter);
        out.bias = 0.45;
        break;
    }
    return shown(out);
}

/// It starts as patches, closes, and in rain comes lower and gets thick and dark
CloudLayer deckLayer(const CloudRecipe& r, double cloud, double rain, double coverage, double deck) {
    const double closed =
        lerp(lerp(0.85, 0.6, r.deckLumps), 1.0, js::max(smooth(0.8, 1.0, cloud) * 0.6, rain));
    const double density = deck * closed;
    CloudLayer out;
    out.altitude = lerp(r.deckBase, 420.0, rain);
    out.height = lerp(450.0, 900.0, smooth(0.6, 1.0, cloud)) + 2400.0 * js::pow(rain, 0.8);
    // Thin while it is dry, so that light and dark patches show
    out.density = density > 0.02 ? lerp(lerp(0.015, 0.04, r.deckLumps), 0.3, smooth(0.0, 0.6, rain)) : 0.0;
    out.bias = 0.5;
    out.filter = coverage / js::max(density, 0.02);
    out.shadow = true;
    return shown(out);
}

Way turned(const ToGlobe& m, const Way& v) {
    Way out{};
    for (std::size_t i = 0; i < 3; i++)
        out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
    return out;
}
Way along(const Way& from, const Way& way, double far) {
    return {from[0] + way[0] * far, from[1] + way[1] * far, from[2] + way[2] * far};
}

/// The place in the pattern over a point of the globe, on the one of its six sides where the circuits are:
/// `patternAt` in clouds.glsl
std::array<double, 2> patternAt(const Way& p) {
    const double length = js::hypot(p[0], p[1], p[2]);
    const double x = p[1] / length;
    const double y = p[2] / length;
    const double q = -2.0 * x * x + 2.0 * y * y - 3.0;
    const double u = std::sqrt(1.5 + x * x - y * y - 0.5 * std::sqrt(-24.0 * x * x + q * q));
    return {u * 0.5 + 0.5, std::sqrt(6.0 / (3.0 - u * u)) * y * 0.5 + 0.5};
}

} // namespace

CloudRecipe pickClouds(std::uint32_t seed, double cloud, double rain) {
    SeededChance chance(seed);
    const std::size_t sky = cloud < 0.12 ? 0 : cloud < 0.6 && rain < 0.05 ? 1 : 2;
    // Always all of them in this order, so that a seed has the same heights in any weather
    CloudRecipe out;
    out.repeat = lerp(80.0, 140.0, chance());
    for (double& at : out.offset)
        at = chance();
    for (double& at : out.shapeOffset)
        at = chance();
    out.calmDrift = chance() * 2.0 * std::numbers::pi;
    out.cumulusBase = lerp(750.0, 1500.0, chance());
    // One clear day in five has none
    const double fair = chance();
    out.fairWeather = fair < 0.2 ? 0.0 : (fair - 0.2) / 0.8;
    out.growth = chance();
    out.mid = drawn(chance(), kMidOdds[sky]);
    out.midAltitude = lerp(2600.0, 4600.0, chance());
    const double thickness = chance();
    out.midThickness =
        out.mid == MidCloud::Altostratus ? lerp(700.0, 1500.0, thickness) : lerp(250.0, 600.0, thickness);
    out.midAmount = chance();
    out.high = drawn(chance(), kHighOdds[sky]);
    out.highAltitude = lerp(6500.0, 8000.0, chance());
    out.highAmount = chance();
    out.deckBase = lerp(600.0, 1200.0, chance());
    out.deckOnset = lerp(0.5, 0.65, chance());
    out.deckLumps = chance();
    return out;
}

bool CloudSky::any() const {
    return std::ranges::any_of(layers, [](const CloudLayer& l) { return l.height > 0.0; });
}

CloudSky cloudSky(const CloudRecipe& recipe, double cloudIn, double rainIn) {
    const double cloud = share(cloudIn);
    const double rain = share(rainIn);
    const double coverage = lerp(kLeastCoverage, kMostCoverage, smooth(0.3, 0.95, cloud));
    const double deck = deckOf(recipe, cloud, rain);
    return {coverage,
            {cumulus(recipe, cloud, rain, coverage, deck), middle(recipe, cloud, rain, coverage),
             high(recipe, coverage, deck), deckLayer(recipe, cloud, rain, coverage, deck)}};
}

std::vector<std::string> cloudNames(const CloudRecipe& recipe, double cloud, double rain) {
    const CloudSky sky = cloudSky(recipe, cloud, rain);
    std::vector<std::string> out;
    const bool deck = sky.layers[3].height > 0.0;
    if (deck)
        out.emplace_back(rain > 0.25                                                    ? "nimbostratus"
                         : deckOf(recipe, cloud, rain) > 0.9 && recipe.deckLumps < 0.35 ? "stratus"
                                                                                        : "stratocumulus");
    if (const double height = sky.layers[0].height; height > 0.0)
        out.emplace_back(deck && rain > 0.25 ? "scud"
                         : height > 2000.0   ? "cumulus congestus"
                         : height > 800.0    ? "cumulus mediocris"
                                             : "cumulus humilis");
    if (sky.layers[1].height > 0.0)
        out.emplace_back(recipe.mid == MidCloud::Altocumulus ? "altocumulus" : "altostratus");
    if (sky.layers[2].height > 0.0)
        out.emplace_back(recipe.high == HighCloud::Cirrus         ? "cirrus"
                         : recipe.high == HighCloud::Cirrostratus ? "cirrostratus"
                                                                  : "cirrocumulus");
    return out;
}

CloudHeights cloudHeights(const CloudSky& sky) {
    CloudHeights out;
    const auto widen = [](double& lowest, double& highest, const CloudLayer& layer) {
        lowest = highest == 0.0 ? layer.altitude : std::min(lowest, layer.altitude);
        highest = std::max(highest, layer.altitude + layer.height);
    };
    for (const CloudLayer& layer : sky.layers) {
        if (layer.height <= 0.0)
            continue;
        widen(out.lowest, out.highest, layer);
        if (layer.shadow)
            widen(out.shadowLowest, out.shadowHighest, layer);
    }
    return out;
}

double underClouds(const CloudSky& sky) {
    return sky.any() ? cloudHeights(sky).lowest - kUnder : 1e6;
}

const ToGlobe& toGlobe() {
    static const ToGlobe turn = [] {
        const double latitude = kLatitude * kRadians;
        const double longitude = kLongitude * kRadians;
        const double sinLat = std::sin(latitude);
        const double cosLat = std::cos(latitude);
        const double sinLong = std::sin(longitude);
        const double cosLong = std::cos(longitude);
        const Way east{-sinLong, cosLong, 0.0};
        const Way north{-sinLat * cosLong, -sinLat * sinLong, cosLat};
        const Way up{cosLat * cosLong, cosLat * sinLong, sinLat};
        // Of the world's +x and +z, how much is east and how much north
        const double sinNorth = std::sin(northAzimuth() * kRadians);
        const double cosNorth = std::cos(northAzimuth() * kRadians);
        ToGlobe out{};
        for (std::size_t i = 0; i < 3; i++)
            out[i] = {-cosNorth * east[i] + sinNorth * north[i], up[i],
                      sinNorth * east[i] + cosNorth * north[i]};
        return out;
    }();
    return turn;
}

std::array<double, 2> cloudDrift(const CloudRecipe& recipe, const std::array<double, 2>& wind) {
    const double strength = js::hypot(wind[0], wind[1]);
    const Way way = strength < 0.1 ? Way{js::sin(recipe.calmDrift), 0.0, js::cos(recipe.calmDrift)}
                                   : Way{wind[0] / strength, 0.0, wind[1] / strength};
    const double speed = js::max(kLeastDrift, kWindAloft * strength);
    // The place of the circuits on the globe, which isn't quite round
    const ToGlobe& turn = toGlobe();
    const Way up = turned(turn, {0.0, 1.0, 0.0});
    const double flat = kPole * kPole / (kEquator * kEquator);
    const double radius = kEquator / std::sqrt(1.0 - (1.0 - flat) * up[2] * up[2]);
    const Way over = along({radius * up[0], radius * up[1], radius * flat * up[2]}, up, kDriftHeight);
    // How far the pattern's place moves over two kilometres of the wind's way; it goes the other way itself
    constexpr double kStep = 1000.0;
    const Way blown = turned(turn, way);
    const auto from = patternAt(along(over, blown, -kStep));
    const auto to = patternAt(along(over, blown, kStep));
    const double by = -recipe.repeat * speed / (2.0 * kStep);
    return {(to[0] - from[0]) * by, (to[1] - from[1]) * by};
}

CloudLook cloudLook(const SkyMoment& m) {
    const double gloom = m.rain * (0.75 + 0.25 * m.cloud);
    const double night = nightShare(m.elevation);
    const double sunUp = smoothStep(js::sin(m.elevation * kRadians), 0.02, 0.22);
    return {kBrightness * (1.0 - 0.45 * gloom),
            js::min(1.0, 0.7 * gloom + 0.3 * smoothStep(m.cloud, 0.8, 1.0)),
            {kNightGlow[0] * night, kNightGlow[1] * night, kNightGlow[2] * night},
            0.34 * sunUp * (1.0 - 0.85 * gloom) * (1.0 - 0.65 * smoothStep(m.cloud, 0.78, 1.0)) *
                (1.0 - smoothStep(m.cloud, kClosing, kClosed))};
}

} // namespace lcd
