#include "sim/tyre_marks.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

constexpr double kSlideStart = 1.1;
constexpr double kSlideWhole = 2.0;
constexpr double kLockedCounts = 3.0;
// kW
constexpr double kFirstMark = 12.0;
constexpr double kDarkestMark = 90.0;
constexpr double kFirstSmoke = 25.0;
constexpr double kThickestSmoke = 150.0;

/// As this file of the web's has it, which rounds otherwise than Three.js's
double smooth(double low, double high, double x) {
    const double t = js::min(1.0, js::max(0.0, (x - low) / (high - low)));
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

double lockedShare(double tread, double road) {
    return js::min(1.0, js::max(0.0, -tread / js::max(3.0, std::abs(road))));
}

double slideHeat(const TyreSlide& tyre) {
    if (!(tyre.load > kLeastMarkLoad) || !(tyre.speed > 0.0))
        return 0.0;
    const double sliding = smooth(kSlideStart, kSlideWhole, tyre.slip);
    if (sliding <= 0.0)
        return 0.0;
    return (tyre.load * tyre.speed * sliding * (1.0 + kLockedCounts * tyre.locked)) / 1000.0;
}

double markLevel(const TyreSlide& tyre) {
    return smooth(kFirstMark, kDarkestMark, slideHeat(tyre));
}

double smokeLevel(const TyreSlide& tyre) {
    return smooth(kFirstSmoke, kThickestSmoke, slideHeat(tyre));
}

Under underWheel(Surface surface, double load) {
    if (!(load > kLeastMarkLoad))
        return Under::Nothing;
    switch (surface) {
    case Surface::Kerb:
    case Surface::Sausage:
        return Under::Kerb;
    case Surface::Runoff:
        return Under::Paved;
    case Surface::Gravel:
        return Under::Gravel;
    case Surface::Grass:
        return Under::Grass;
    default:
        return Under::Road;
    }
}

} // namespace lcd
