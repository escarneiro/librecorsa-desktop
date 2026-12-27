#include "content/tyre_look.hpp"

#include <algorithm>

namespace lcd {

namespace {

/// A tread looks worn out from here on (%)
constexpr double kWornOut = 70.0;
/// Its sheen begins to go, and is gone (degC)
constexpr double kHotFrom = 105.0;
constexpr double kHotWhole = 135.0;

} // namespace

TyreLook tyreLookOf(const TyreReading& tyre) {
    const auto share = [](double x) { return std::clamp(x, 0.0, 1.0); };
    return {.worn = share(tyre.wearPct / kWornOut),
            .hot = share((tyre.temp - kHotFrom) / (kHotWhole - kHotFrom)),
            .grained = share(tyre.graining),
            .blistered = share(tyre.blistering),
            .pickedUp = share(tyre.dirt)};
}

} // namespace lcd
