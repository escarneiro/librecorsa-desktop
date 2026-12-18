#include "sim/wet_tyre.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// Depths from which the road counts as damp and as wet
constexpr double kDamp = 0.08;
constexpr double kWet = 0.5;
/// The speed that `WetTraits::clears` is for
constexpr double kClearingSpeed = 55.6;

double share(double x) {
    return js::min(1.0, js::max(0.0, x));
}

/// As `share`, for values that may not be numbers
double safeShare(double x) {
    return share(std::isfinite(x) ? x : 0.0);
}

/// The grip left by aquaplaning, 1 for none
double aquaplaning(const WetTraits& tyre, double water, double speed, double wear) {
    if (!(water > 0.0))
        return 1.0;
    const double worn = safeShare(wear);
    const double clearing = tyre.treadDepth > 0.0 ? 1.0 - 0.55 * worn : 1.0 - 0.2 * worn;
    const double capacity =
        js::max(0.15, tyre.clears * clearing) * js::pow(kClearingSpeed / js::max(12.0, std::abs(speed)), 0.7);
    return 1.0 - 0.8 * smoothStep(water / capacity, 0.7, 1.8);
}

} // namespace

double wetness(double water) {
    if (!(water > 0.0))
        return 0.0;
    return 1.0 - js::exp(-water / 0.4);
}

double wetGrip(const WetTraits& tyre, double water, double speed, double severity, double wear) {
    if (!(water > 0.0) || !(severity > 0.0))
        return 1.0;
    const double film = 1.0 - (1.0 - tyre.wetGrip) * wetness(water);
    const double slick = tyre.treadDepth == 0.0 ? 1.0 - 0.14 * smoothStep(water, kDamp, kWet) : 1.0;
    const double deep = water > kWet ? 1.0 - 0.14 * smoothStep(water, kWet, 2.6) : 1.0;
    const double full = film * slick * deep * aquaplaning(tyre, water, speed, wear);
    return 1.0 - (1.0 - full) * js::min(1.0, severity);
}

double wetRubberGrip(const WetTraits& tyre, double surfaceTemperature, double slidingSpeed, double load,
                     double wetness) {
    if (!(wetness > 0.0))
        return 1.0;
    const double wet = wetness > 1.0 ? 1.0 : wetness;
    const double sliding = slidingSpeed > 0.0 ? slidingSpeed : 0.0;
    const double loadShare = (load > 0.0 ? load : 0.0) / 3800.0;

    // The tips of the road's grain heat the rubber as it slides over them, and water cools it
    const double quench = 1.0 - 0.62 * wet;
    const double heating =
        3.2 * (loadShare > 2.2 ? 2.2 : loadShare) * std::sqrt(sliding < 25.0 ? sliding : 25.0) * quench;
    const double flash = heating > 24.0 ? 24.0 : heating;

    // Williams, Landel and Ferry: warmer rubber acts as if it were rubbed more slowly, and it grips best at
    // one rate
    double off = surfaceTemperature + 0.35 * flash - (92.0 + tyre.temperatureShift);
    if (off < -75.0)
        off = -75.0;
    else if (off > 80.0)
        off = 80.0;
    const double shift = (-8.86 * off) / (101.6 + off);
    const double rate = shift + js::log10(sliding > 0.08 ? sliding : 0.08);
    const double fromBest = rate + 0.35;
    const double grip = js::exp(-0.028 * fromBest * fromBest);

    const double blend = wet * 0.85 > 1.0 ? 1.0 : wet * 0.85;
    const double result = 1.0 + (grip * (1.0 + 0.035 * (flash / 12.0)) - 1.0) * blend;
    return result < 0.84 ? 0.84 : result > 1.05 ? 1.05 : result;
}

double wetTrail(const WetTraits& tyre, double water, double speed, double wear) {
    if (!(water > 0.0))
        return 1.0;
    const double grip = aquaplaning(tyre, water, speed, wear);
    const double film = 1.0 - 0.12 * wetness(water) * (tyre.treadDepth == 0.0 ? 1.0 : 0.45);
    return js::max(0.25, film * (0.3 + 0.7 * grip));
}

double wetRelaxation(double load, double referenceLoad, double wetness) {
    const double wet = safeShare(wetness);
    if (!(wet > 0.0))
        return 1.0;
    const double loadRatio = js::min(2.5, js::max(0.35, load / js::max(500.0, referenceLoad)));
    const double longerPatch = js::pow(loadRatio, 0.16);
    return js::min(1.22, js::max(0.76, longerPatch * (1.0 - 0.14 * wet)));
}

double waterDrag(double water, double speed, double tyreWidth, double load) {
    if (!(water > 0.6) || !(speed > 1.0) || !(load > 10.0))
        return 0.0;
    const double depth = js::min(0.0045, (water - 0.6) * 0.001);
    const double v = js::min(95.0, std::abs(speed));
    const double drag = 0.5 * 1000.0 * 0.16 * js::max(0.2, tyreWidth) * depth * v * v;
    return js::min(0.14 * load, drag);
}

double wetSurfaceGrip(double wetFriction, double wetness, double severity) {
    return 1.0 + (wetFriction - 1.0) * share(wetness * js::min(1.0, severity));
}

double wetWear(const WetTraits& tyre, double wetness) {
    return tyre.dryWear + (tyre.wetWear - tyre.dryWear) * share(wetness);
}

double wetHeat(const WetTraits& tyre, double wetness) {
    return tyre.dryHeat + (1.0 - tyre.dryHeat) * share(wetness);
}

double wetRoadCooling(double wetness, double speed) {
    return share(wetness) * (20.0 + 1.6 * std::abs(speed));
}

double wetAirCooling(double wetness, double speed) {
    return smoothStep(share(wetness), 0.05, 0.45) * (2.5 + 0.18 * std::abs(speed));
}

double wetRimCooling(double wetness, double speed) {
    return smoothStep(share(wetness), 0.08, 0.5) * (0.45 + 0.035 * std::abs(speed));
}

} // namespace lcd
