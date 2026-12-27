#include "input/free_look.hpp"

#include "core/jsmath.hpp"
#include "input/driving.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kDeadzone = 0.12;
constexpr double kOuter = 0.03;
constexpr double kLinearity = 1.8;
// Degrees at the stick's end, and at most however far the player lets it go
constexpr double kYaw = 110.0;
constexpr double kMostYaw = 150.0;
constexpr double kUp = 30.0;
constexpr double kMostUp = 50.0;
constexpr double kDown = 40.0;
constexpr double kMostDown = 55.0;

} // namespace

LookAngles stickToLook(double x, double y, const FreeLookTuning& tuning) {
    LookAngles out;
    if (!std::isfinite(x) || !std::isfinite(y))
        return out;
    const double pushed = js::hypot(x, y);
    const double shaped = shapeStick(pushed, kDeadzone, kOuter, kLinearity);
    if (!(shaped > 0.0))
        return out;
    constexpr double kPerDegree = std::numbers::pi / 180.0;
    const double range = js::min(1.5, js::max(0.5, std::isfinite(tuning.range) ? tuning.range : 1.0));
    const double across = (x / pushed) * shaped;
    const double up = (-y / pushed) * shaped * (tuning.invertY ? -1.0 : 1.0);
    if (across != 0.0)
        out.yaw = -js::min(kMostYaw, kYaw * range) * kPerDegree * across;
    if (up != 0.0)
        out.pitch =
            (up > 0.0 ? js::min(kMostUp, kUp * range) : js::min(kMostDown, kDown * range)) * kPerDegree * up;
    return out;
}

} // namespace lcd
