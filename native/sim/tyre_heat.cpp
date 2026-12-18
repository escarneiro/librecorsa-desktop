#include "sim/tyre_heat.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// Of the skin (J/K)
constexpr double kSkinCapacity = 300.0;
constexpr double kSkinHeatShare = 0.36;
/// Slips at which the skin starts to warm, and at which all of that heat goes into it
constexpr double kFlashFrom = 1.05;
constexpr double kFlashFull = 1.55;
/// Seconds to cool down, at rest
constexpr double kSkinCooling = 3.4;
constexpr double kHottestFlash = 72.0;

/// Degrees over the best temperature that cost nothing
constexpr double kSurfaceMargin = 16.0;
constexpr double kCarcassMargin = 10.0;
constexpr double kLeastHotGrip = 0.78;

double weighted(const Strips& values, const Strips& loads) {
    return loads[0] * values[0] + loads[1] * values[1] + loads[2] * values[2];
}

/// Williams, Landel and Ferry's law of how rubber changes with temperature
double hotGrip(double over, double sensitivity) {
    if (!(over > 0.0))
        return 1.0;
    const double degrees = over > 160.0 ? 160.0 : over;
    const double shift = (-8.86 * degrees) / (101.6 + degrees);
    const double grip = 1.0 - sensitivity * (1.0 - js::exp(-0.0102 * shift * shift));
    return grip < kLeastHotGrip ? kLeastHotGrip : grip;
}

} // namespace

double stepFlash(Strips& flash, const FlashInput& input) {
    if (!(input.step > 0.0) || !std::isfinite(input.step))
        return weighted(flash, input.loads);
    const double sliding = smoothStep(std::isfinite(input.slip) ? input.slip : 0.0, kFlashFrom, kFlashFull);
    const double wet = input.wetness > 0.0 ? (input.wetness > 1.0 ? 1.0 : input.wetness) : 0.0;
    const double quench = 1.0 - 0.65 * wet;
    const double heat =
        sliding > 0.0 && input.heat > 0.0 ? kSkinHeatShare * input.heat * sliding * quench : 0.0;

    const double speed = input.speed > 0.0 ? input.speed : 0.0;
    const double cooling = kSkinCooling / (1.0 + 0.012 * speed + 1.8 * wet);
    const double kept = 1.0 / (1.0 + input.step / cooling);
    const double degreesPerWatt = input.step / (kSkinCapacity * (input.size > 0.2 ? input.size : 1.0));
    for (std::size_t i = 0; i < flash.size(); i++) {
        const double before = flash[i] > 0.0 && std::isfinite(flash[i]) ? flash[i] : 0.0;
        const double room = before < kHottestFlash ? 1.0 - before / kHottestFlash : 0.0;
        const double stripHeat = heat * (input.loads[i] * 3.0) * room;
        const double after = (before + stripHeat * degreesPerWatt) * kept;
        flash[i] = after > 0.0 ? (after < kHottestFlash ? after : kHottestFlash) : 0.0;
    }
    return weighted(flash, input.loads);
}

double overheatedGrip(const Strips& surface, const Strips& flash, const Strips& carcass, const Strips& loads,
                      double best, double sensitivity) {
    if (!(sensitivity > 0.0))
        return 1.0;
    Strips over{};
    bool hot = false;
    for (std::size_t i = 0; i < over.size(); i++) {
        const double outside = surface[i] + flash[i] - (best + kSurfaceMargin);
        const double inside = carcass[i] - (best + kCarcassMargin);
        over[i] = outside > inside ? outside : inside;
        hot = hot || over[i] > 0.0;
    }
    // Not only quicker: shares that don't add up to exactly 1 would come out as a loss
    if (!hot)
        return 1.0;
    const double grip = weighted(
        {hotGrip(over[0], sensitivity), hotGrip(over[1], sensitivity), hotGrip(over[2], sensitivity)}, loads);
    return grip < kLeastHotGrip ? kLeastHotGrip : grip > 1.0 ? 1.0 : grip;
}

double overheating(const TyreData& tyre) {
    if (tyre.heat.overheating)
        return clamp(*tyre.heat.overheating, 0.0, 1.5);
    // Rain tyres
    if (tyre.wet && tyre.wet->temperatureShift < -5.0)
        return 1.0;
    // Street tyres
    if (tyre.heat.surfaceCapacity <= 1200.0 && tyre.force.frictionY <= 1.30)
        return 0.50;
    // F1 slicks
    if (tyre.heat.best[1] >= 100.0)
        return 1.05;
    // GT and prototype slicks
    if (tyre.force.frictionY >= 1.50 && tyre.heat.surfaceCapacity >= 1400.0)
        return 0.95;
    // Old racing tyres
    return 0.65;
}

double rollingHeatShare(double temperature, double best) {
    return std::clamp(js::exp((best - temperature) / 70.0), 0.4, 1.0);
}

double wearAtTemperature(double temperature, double best) {
    // 2 % more for each degree
    static const double perDegree = js::log(1.02);
    return std::clamp(js::exp(perDegree * (temperature - best)), 0.5, 3.0);
}

double heatHistoryGrip(double degreeSeconds, double loss) {
    return 1.0 - js::min(0.08, loss * std::sqrt(js::max(0.0, degreeSeconds) / 1000.0));
}

} // namespace lcd
