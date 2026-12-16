#include "sim/brake_pressure.hpp"

#include "core/jsmath.hpp"

#include <algorithm>

namespace lcd {

BrakeLags brakeLags(bool byWire, double torque) {
    if (byWire)
        return {.build = 0.012, .release = 0.012, .absBuild = 0.01, .absRelease = 0.006};
    if (torque < 2400.0)
        return {.build = 0.018, .release = 0.016, .absBuild = 0.014, .absRelease = 0.008};
    return {.build = 0.015, .release = 0.014, .absBuild = 0.012, .absRelease = 0.007};
}

double stepBrakePressure(double pressure, double wanted, bool abs, const BrakeLags& lags, double step) {
    const double target = std::clamp(wanted, 0.0, 1.0);
    if (!(step > 0.0))
        return std::clamp(pressure, 0.0, 1.0);
    const bool rising = target >= pressure;
    const double lag =
        abs ? (rising ? lags.absBuild : lags.absRelease) : (rising ? lags.build : lags.release);
    const double share = lag > 1e-6 ? 1.0 - js::exp(-step / lag) : 1.0;
    const double next = pressure + (target - pressure) * share;
    if (target <= 0.0 && next < 1e-4)
        return 0.0;
    return std::clamp(next, 0.0, 1.0);
}

} // namespace lcd
