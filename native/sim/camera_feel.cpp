#include "sim/camera_feel.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

constexpr double kMostWiderDeg = 12.0;

struct Speeds {
    double begins;
    double whole;
};
// km/h
constexpr Speeds kEffects{60.0, 320.0};
constexpr Speeds kBlur{120.0, 330.0};

double share(double kmh, const Speeds& over) {
    const double t = js::min(1.0, js::max(0.0, (kmh - over.begins) / (over.whole - over.begins)));
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

CameraFeelNow cameraFeelNow(const CameraFeel& wanted, bool onCar, double kmh) {
    if (!onCar && !wanted.outside)
        return {};
    const double speed = std::isfinite(kmh) ? std::abs(kmh) : 0.0;
    const double now = share(speed, kEffects);
    return {wanted.widening * kMostWiderDeg * now, wanted.darkening * now, wanted.blur * share(speed, kBlur),
            wanted.shake};
}

} // namespace lcd
