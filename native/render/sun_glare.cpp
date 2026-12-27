#include "render/sun_glare.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// The exposure falls by at most this many stops
constexpr double kStops = 0.4;
constexpr double kGlowsFrom = 1.1;
constexpr double kGlowsLater = 0.4;
/// A frame longer than this counts as this long (s)
constexpr double kLongestFrame = 0.25;
/// How fast an eye gets used to more light, and to less (s)
constexpr double kCloses = 0.5;
constexpr double kOpens = 1.2;

double smooth(double x, double low, double high) {
    const double t = clamp((x - low) / (high - low), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

double SunGlare::dazzling(const Direction& view, const Direction& toSun, double elevationDeg, double cloud,
                          double rain) {
    // Lower its light is weak, higher it is out of the picture
    const double height = smooth(elevationDeg, 2.0, 5.0) * (1.0 - smooth(elevationDeg, 25.0, 35.0));
    if (!(height > 0.0))
        return 0.0;
    const double cosine = view[0] * toSun[0] + view[1] * toSun[1] + view[2] * toSun[2];
    if (!std::isfinite(cosine))
        return 0.0;
    const double apartDeg = js::acos(js::max(-1.0, js::min(1.0, cosine))) * 180.0 / std::numbers::pi;
    const double facing = 1.0 - smooth(apartDeg, 35.0, 65.0);
    const double seen = 1.0 - smooth(js::max(cloud, rain), 0.3, 0.8);
    return height * facing * seen;
}

void SunGlare::advance(double seconds, double dazzling) {
    if (!now_) {
        now_ = dazzling;
        return;
    }
    const double time = js::min(kLongestFrame, seconds);
    if (time > 0.0)
        now_ = dazzling + (*now_ - dazzling) * js::exp(-time / (dazzling > *now_ ? kCloses : kOpens));
}

double SunGlare::exposure() const {
    return js::pow(2.0, -kStops * now());
}

double SunGlare::glowsFrom() const {
    return kGlowsFrom + kGlowsLater * now();
}

} // namespace lcd
