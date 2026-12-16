#pragma once

#include "core/jsmath.hpp"

/// The air in a tyre as an ideal gas. Pressures are psi over the outside air's, temperatures °C.
namespace lcd {

/// The outside air's, at any height (psi)
inline constexpr double kAirPressure = 14.6959;
inline constexpr double kKelvin = 273.15;

/// The pressure once the gas has gone from one temperature to another in a fixed volume
inline double pressureAtTemperature(double pressure, double from, double to) {
    return ((pressure + kAirPressure) * (to + kKelvin)) / (from + kKelvin) - kAirPressure;
}

/// The same in a carcass that stretches by `stretch` of its volume per psi gained, so that the pressure rises
/// less
inline double hotPressure(double cold, double coldTemperature, double gas, double stretch) {
    const double before = cold + kAirPressure;
    const double fixed = (before * (gas + kKelvin)) / (coldTemperature + kKelvin);
    const double after = stretch > 0.0 ? fixed / (1.0 + stretch * js::max(0.0, fixed - before)) : fixed;
    return after - kAirPressure;
}

/// The other way round: what to set at `coldTemperature` for `hot` with the gas at `gas`
inline double coldPressure(double hot, double coldTemperature, double gas, double stretch) {
    const double ratio = (gas + kKelvin) / (coldTemperature + kKelvin);
    const double after = hot + kAirPressure;
    const double divisor = ratio - (ratio > 1.0 ? after * stretch * (ratio - 1.0) : 0.0);
    return after / divisor - kAirPressure;
}

} // namespace lcd
