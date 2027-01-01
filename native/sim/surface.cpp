#include "sim/surface.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// m/s at which loose ground holds a tyre the most
constexpr double kFullDragSpeed = 20.0;
/// Between these speeds the drag falls to a share of itself
constexpr double kSkimFrom = 22.0;
constexpr double kSkimTo = 50.0;
constexpr double kSkimShare = 0.45;

/// The kerb's outline: metres from the road's edge, and heights
constexpr std::array<double, 5> kKerbAcross = {kKerbStart, 0.05, 0.45, 0.95, kKerbEnd};
constexpr std::array<double, 5> kKerbHeights = {0.0, 0.018, 0.032, 0.026, 0.0};

/// The most of a block's length that its climb may take
constexpr double kLongestRise = 0.95;

} // namespace

double ploughDrag(const SurfaceTraits& surface, double load, double speed) {
    if (!(surface.drag > 0.0) || !(load > 0.0) || !(speed > 0.0))
        return 0.0;
    const double x = js::min(1.0, speed / kFullDragSpeed);
    const double k = js::min(1.0, js::max(0.0, (speed - kSkimFrom) / (kSkimTo - kSkimFrom)));
    const double skim = 1.0 - (1.0 - kSkimShare) * k * k * (3.0 - 2.0 * k);
    return surface.drag * load * x * x * (3.0 - 2.0 * x) * skim;
}

double kerbHeight(double outwards) {
    if (outwards <= kKerbStart || outwards >= kKerbEnd)
        return 0.0;
    std::size_t i = 0;
    while (outwards > kKerbAcross[i + 1])
        i++;
    const double share = (outwards - kKerbAcross[i]) / (kKerbAcross[i + 1] - kKerbAcross[i]);
    return kKerbHeights[i] + (kKerbHeights[i + 1] - kKerbHeights[i]) * share;
}

double bumpAt(const SurfaceTraits& surface, double along, double fade, bool exact) {
    if (surface.bumpHeight <= 0.0 || surface.bumpLength <= 0.0)
        return 0.0;
    if (surface.bumpRise > 0.0) {
        const double rise = js::min(surface.bumpRise, kLongestRise);
        const double blocks = along / surface.bumpLength;
        const double share = blocks - std::floor(blocks);
        return surface.bumpHeight * fade * (share < rise ? share / rise : (1.0 - share) / (1.0 - rise));
    }
    const double angle = (2.0 * std::numbers::pi * along) / surface.bumpLength;
    return surface.bumpHeight * fade * (exact ? exact::sin(angle) : js::sin(angle));
}

} // namespace lcd
