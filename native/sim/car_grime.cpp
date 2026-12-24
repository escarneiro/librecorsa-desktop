#include "sim/car_grime.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// A tyre picks up as much from the marbles beside the racing line: not a car's dirt yet
constexpr double kOnLine = 0.3;
/// A second, with tyres all dirty at 30 m/s
constexpr double kGain = 0.09;
constexpr double kDirtySpeed = 30.0;
/// Of mud, more than that
constexpr double kMudGain = 1.5;
/// Seconds for steady rain to take two thirds off
constexpr double kWash = 70.0;
/// Seconds for heavy rain to wet it two thirds through
constexpr double kWetting = 4.0;
constexpr double kNoRain = 0.02;
/// Seconds to dry once the rain stops, standing; as fast again for each `kDryingAir` (m/s) that it drives
constexpr double kDrying = 240.0;
constexpr double kDryingAir = 15.0;
/// No frame counts for more (s)
constexpr double kLongest = 0.25;

double share(double x) {
    return js::min(1.0, js::max(0.0, x));
}

/// 0 for what isn't a number
double finite(double x) {
    return std::isfinite(x) ? x : 0.0;
}

} // namespace

CarGrime grimeAfter(const CarGrime& before, const GrimeSource& source, double seconds) {
    const double step = js::min(js::max(finite(seconds), 0.0), kLongest);
    const double rain = share(finite(source.rain));
    const double speed = js::max(0.0, finite(source.speed));
    double tyres = 0.0;
    for (const double tyre : source.tyres)
        tyres += share(tyre);
    tyres = js::max(0.0, tyres / 4.0 - kOnLine) / (1.0 - kOnLine);

    CarGrime after;
    after.dirt = before.dirt + kGain * (1.0 + kMudGain * share(finite(source.mud))) * tyres *
                                   js::min(2.0, speed / kDirtySpeed) * step;
    if (rain > 0.0)
        after.dirt *= js::exp((-rain * step) / kWash);
    after.dirt = share(after.dirt);
    if (rain > kNoRain)
        after.wet = before.wet + (1.0 - before.wet) * (1.0 - js::exp((-rain * step) / kWetting));
    else
        after.wet = js::max(0.0, before.wet - (step / kDrying) * (1.0 + speed / kDryingAir));
    return after;
}

} // namespace lcd
