#include "v4/tyre_water.hpp"

#include "core/jsmath.hpp"
#include "v4/rust.hpp"
#include "v4/tyre_heat.hpp"

#include <cmath>
#include <limits>

namespace lcd::v4 {

namespace {
constexpr double kReferenceSpeed = 40.0;
constexpr double kSlickReferenceSpeed = 17.63;
constexpr double kKpaPerPsi = 6.894'757;
constexpr double kReferenceKpa = 100.0;
constexpr double kReferenceWater = 2.5;
constexpr double kLiftMost = 0.80;
constexpr std::array<double, 2> kLiftRamp{0.85, 1.35};
constexpr std::array<double, 2> kDepthRamp{0.3, 1.2};
constexpr double kLengthLoss = 0.6;
constexpr double kPloughFrom = 0.6;
constexpr double kPloughCd = 0.16;
constexpr double kWaterDensity = 1000.0;
constexpr double kWornTreadLoss = 0.55;
constexpr double kWornSlickLoss = 0.2;
constexpr double kDampMm = 0.08;
constexpr double kWetMm = 0.5;

bool positive(double x) {
    return x > 0.0;
}
} // namespace

double wetnessOfFilm(double waterMm) {
    if (!(waterMm > 0.0))
        return 0.0;
    return 1.0 - exact::exp(-waterMm / 0.4);
}

double clearingMm(const WetTraits& traits, double wear) {
    const double w = js::min(1.0, js::max(0.0, std::isfinite(wear) ? wear : 0.0));
    const bool treaded = traits.treadDepthMm.value_or(0.0) > 0.0;
    return traits.clearMm * (1.0 - (treaded ? kWornTreadLoss : kWornSlickLoss) * w);
}

double criticalSpeed(double kpa, double waterMm, double clearMm) {
    const double h = js::max(0.1, waterMm);
    const double drain = exact::sqrt(1.0 + js::max(0.0, clearMm) / h);
    const double depth = exact::sqrt(exact::sqrt(kReferenceWater / js::max(0.25, waterMm)));
    return kReferenceSpeed * exact::sqrt(js::max(0.0, kpa) / kReferenceKpa) * drain * depth;
}

double planingSpeed(double kpa, double waterMm, double clearMm) {
    return criticalSpeed(kpa, waterMm, clearMm) * (kSlickReferenceSpeed / kReferenceSpeed);
}

double filmGrip(const WetTraits& traits, double waterMm, double severity) {
    if (!positive(waterMm) || !positive(severity))
        return 1.0;
    const double wet = wetnessOfFilm(waterMm);
    const double film = 1.0 - (1.0 - traits.wetGrip) * wet;
    const bool slick = traits.treadDepthMm.value_or(0.0) == 0.0;
    const double boundary = slick ? 1.0 - 0.14 * smoothstep(waterMm, kDampMm, kWetMm) : 1.0;
    const double deep = waterMm > kWetMm ? 1.0 - 0.14 * smoothstep(waterMm, kWetMm, 2.6) : 1.0;
    const double full = film * boundary * deep;
    return 1.0 - (1.0 - full) * js::min(1.0, severity);
}

WaterOutput tyreWater(const WetTraits& traits, const WaterInput& in) {
    WaterOutput out;
    out.gripShares = in.shares;
    const double water = in.waterMm;
    if (!positive(water) || !positive(in.fz))
        return out;
    const double v = std::fabs(in.speed);
    const double clear = clearingMm(traits, in.wear);
    out.clearMm = clear;
    out.filmGrip = filmGrip(traits, water, in.severity);
    const double stripArea = 2.0 * js::max(0.02, in.halfLength) * js::max(0.05, in.width) / 3.0;
    const double depthRamp =
        smoothstep(water, kDepthRamp[0], kDepthRamp[1]) * js::min(1.0, js::max(0.0, in.severity));
    const bool slick = traits.treadDepthMm.value_or(0.0) == 0.0;
    double lifted = 0.0;
    double vcMean = 0.0;
    std::array<double, 3> kept{};
    for (std::size_t s = 0; s < 3; ++s) {
        double p = 0.0;
        double vc = 0.0;
        if (slick) {
            p = js::max(0.0, in.pressurePsi) * kKpaPerPsi * 3.0 * in.shares[s];
            vc = planingSpeed(p, water, clear);
        } else {
            p = in.fz * in.shares[s] / stripArea / 1000.0;
            vc = criticalSpeed(p, water, clear);
        }
        const double ratio = vc > 0.0 ? v / vc : std::numeric_limits<double>::infinity();
        const double lift = depthRamp * (slick ? js::min(kLiftMost, ratio * ratio)
                                               : kLiftMost * smoothstep(ratio, kLiftRamp[0], kLiftRamp[1]));
        out.stripKpa[s] = p;
        out.criticalSpeed[s] = vc;
        out.lift[s] = lift;
        lifted += in.shares[s] * lift;
        vcMean += in.shares[s] * vc;
        kept[s] = in.shares[s] * (1.0 - lift);
    }
    const double keptSum = kept[0] + kept[1] + kept[2];
    out.hydroplaneRatio = js::min(1.0, lifted / kLiftMost);
    out.gripLoadShare = js::max(0.0, 1.0 - lifted);
    if (keptSum > 0.0)
        out.gripShares = {kept[0] / keptSum, kept[1] / keptSum, kept[2] / keptSum};
    const double reach = vcMean > 0.0 ? js::min(1.0, (v / vcMean) * (v / vcMean)) : 1.0;
    out.halfLengthScale = 1.0 - kLengthLoss * reach * depthRamp;
    const double drainage = js::min(0.9, clear / js::max(0.1, water));
    if (water > kPloughFrom && v > 1.0) {
        const double h = (water - kPloughFrom) * 0.001;
        const double raw =
            0.5 * kWaterDensity * kPloughCd * js::max(0.2, in.width) * h * v * v * (1.0 - drainage);
        out.drag = js::min(0.14 * in.fz, raw);
    }
    out.waterFlux = v * in.width * water;
    return out;
}

} // namespace lcd::v4
