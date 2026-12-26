#include "sim/car_wake.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// Of its drag, what a car saves a car's length behind another
constexpr double kTow = 0.22;
/// Of its downforce, what it loses there at the front and at the rear
constexpr double kFrontLoss = 0.28;
constexpr double kRearLoss = 0.16;
// Past `kFull` metres each fades over so many
constexpr double kFull = 8.0;
constexpr double kTowFades = 46.0;
constexpr double kDirtFades = 56.0;
constexpr double kSprayFull = 6.0;
constexpr double kSprayFades = 68.0;
/// Closer than this the two are side by side, or touch (m)
constexpr double kNearest = 2.2;
/// How wide they are (a bell curve's deviation, m), and how much wider each metre back
constexpr double kDirtWidth = 1.05;
constexpr double kDirtSpreads = 0.026;
constexpr double kTowWidth = 1.35;
constexpr double kTowSpreads = 0.03;
/// Less than this share of either doesn't count
constexpr double kLeast = 0.02;
// Slower than these (m/s) a car feels nothing, and leaves nothing behind it
constexpr double kFeels = 8.0;
constexpr double kStirs = 10.0;

double bell(double aside2, double width) {
    return js::exp(-aside2 / (2.0 * width * width));
}

double squared(double x) {
    return js::pow(x, 2.0);
}

} // namespace

Wake wakeAt(const WakeCar& me, std::span<const WakeCar> cars, double length) {
    if (cars.empty() || me.speed < kFeels || !(length > 0.0))
        return {};
    // Several cars ahead add up less and less: as squares
    double drag = 0.0;
    double front = 0.0;
    double rear = 0.0;
    double spray = 0.0;
    for (const WakeCar& lead : cars) {
        if (!(lead.speed >= kStirs))
            continue;
        double ahead = std::fmod(lead.s - me.s, length);
        if (ahead < 0.0)
            ahead += length;
        if (ahead < kNearest || ahead > kWakeReach)
            continue;

        const double aside = me.lateral - lead.lateral;
        const double aside2 = aside * aside;
        const double inDirt = bell(aside2, kDirtWidth + kDirtSpreads * ahead);
        const double inTow = bell(aside2, kTowWidth + kTowSpreads * ahead);
        if (inTow < kLeast)
            continue;
        const double built = js::min(1.0, (ahead - 1.5) / 4.5);
        const double tow = built * js::exp(-js::max(0.0, ahead - kFull) / kTowFades) * inTow *
                           js::min(1.0, js::max(0.0, (lead.speed - 10.0) / 10.0));
        drag += squared(kTow * tow);
        if (inDirt < kLeast)
            continue;
        const double dirt = built * js::exp(-js::max(0.0, ahead - kFull) / kDirtFades) * inDirt *
                            js::min(1.15, js::max(0.0, (lead.speed - 10.0) / 50.0));
        front += squared(kFrontLoss * dirt);
        rear += squared(kRearLoss * dirt);
        const double plume = built * js::exp(-js::max(0.0, ahead - kSprayFull) / kSprayFades) * inDirt *
                             js::min(1.2, js::max(0.0, (lead.speed - 12.0) / 42.0));
        spray += plume * plume;
    }
    return {.drag = 1.0 - js::min(0.26, std::sqrt(drag)),
            .frontDownforce = 1.0 - js::min(0.32, std::sqrt(front)),
            .rearDownforce = 1.0 - js::min(0.20, std::sqrt(rear)),
            .spray = std::sqrt(spray)};
}

double sprayIn(const Wake& wake, double wetness) {
    const double wet = js::min(1.0, js::max(0.0, std::isfinite(wetness) ? wetness : 0.0));
    return wet > 0.0 ? js::min(1.0, wake.spray * wet) : 0.0;
}

} // namespace lcd
