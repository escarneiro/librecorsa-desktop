#include "v4/flat_spot.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

namespace lcd::v4 {

namespace {
constexpr double kBinArc = 2.0 * std::numbers::pi / static_cast<double>(kFlatBins);
constexpr double kAbrasion = 2.0e-8;
constexpr double kLockSlip = -0.25;
constexpr double kLockRimShare = 0.35;
constexpr double kLeastSpeed = 1.0;

bool positive(double x) {
    return x > 0.0;
}

/// Rust's `as i64`: towards zero, held to its range, NaN 0
std::int64_t asInt(double x) {
    if (std::isnan(x))
        return 0;
    if (x >= 9223372036854775807.0)
        return std::numeric_limits<std::int64_t>::max();
    if (x <= -9223372036854775808.0)
        return std::numeric_limits<std::int64_t>::min();
    return static_cast<std::int64_t>(x);
}

double floorOf(double x) {
    const double t = static_cast<double>(asInt(x));
    return t > x ? t - 1.0 : t;
}

std::size_t wrapBin(std::int64_t k) {
    const auto n = static_cast<std::int64_t>(kFlatBins);
    return static_cast<std::size_t>(((k % n) + n) % n);
}

template <typename F> double forPatchBins(double pos, double halfBins, F&& f) {
    const double hw = js::min(16.0, js::max(0.75, halfBins));
    const std::int64_t lo = asInt(floorOf(pos - hw));
    const std::int64_t hi = asInt(floorOf(pos + hw)) + 1;
    double sum = 0.0;
    for (std::int64_t k = lo; k <= hi; ++k) {
        const double centre = static_cast<double>(k) + 0.5;
        const double u = (centre - pos) / hw;
        if (std::fabs(u) < 1.0) {
            const double w = 1.0 - u * u;
            f(wrapBin(k), w);
            sum += w;
        }
    }
    return sum;
}

std::size_t deepestBin(const std::array<double, kFlatBins>& drop) {
    std::size_t peak = 0;
    for (std::size_t k = 1; k < kFlatBins; ++k)
        if (drop[k] > drop[peak])
            peak = k;
    return peak;
}
} // namespace

double binPosition(double rotation) {
    const double turns = rotation / (2.0 * std::numbers::pi);
    const double frac = turns - floorOf(turns);
    const double p = frac * static_cast<double>(kFlatBins);
    return p >= static_cast<double>(kFlatBins) || !std::isfinite(p) ? 0.0 : p;
}

void FlatSpot::clear() {
    *this = FlatSpot{};
}

double FlatSpot::severity() const {
    return js::min(1.0, deepest / kFlatSpotDeepest);
}

void FlatSpot::abrade(double rotation, double omega, double r, double vx, double kappa, double patchPower,
                      double a, double wearScale, double dt) {
    const double v = std::fabs(vx);
    if (!positive(patchPower) || !positive(wearScale) || !positive(kLockSlip - kappa) ||
        !positive(v - kLeastSpeed) || !positive(dt) || !positive(r))
        return;
    const double rim = std::fabs(omega * r);
    const double lock = (kLockRimShare * v - rim) / (kLockRimShare * v);
    if (!positive(lock))
        return;
    const double work = patchPower * dt * js::min(1.0, lock) * wearScale;
    const double pos = binPosition(rotation);
    const double halfBins = (a / r) / kBinArc;
    std::array<double, 40> weights{};
    std::array<std::size_t, 40> bins{};
    std::size_t n = 0;
    const double sum = forPatchBins(pos, halfBins, [&](std::size_t b, double w) {
        if (n < 40) {
            bins[n] = b;
            weights[n] = w;
            ++n;
        }
    });
    if (!positive(sum))
        return;
    for (std::size_t j = 0; j < n; ++j) {
        const double d = drop[bins[j]];
        const double add = kAbrasion * work * (weights[j] / sum) * js::max(0.0, 1.0 - d / kFlatSpotDeepest);
        const double next = js::min(kFlatSpotDeepest, d + add);
        drop[bins[j]] = next;
        deepest = js::max(deepest, next);
    }
}

FlatSpotSample FlatSpot::sample(double rotation, double omega, double r, double a) const {
    if (!positive(deepest) || !positive(r))
        return {};
    const double pos = binPosition(rotation);
    const double halfBins = js::max(0.0, a) / r / kBinArc;
    const auto envelopeAt = [&](double at) {
        double acc = 0.0;
        const double sum = forPatchBins(at, halfBins, [&](std::size_t b, double w) { acc += w * drop[b]; });
        return sum > 0.0 ? acc / sum : 0.0;
    };
    const double here = envelopeAt(pos);
    const double ahead = envelopeAt(pos + 0.5);
    const double behind = envelopeAt(pos - 0.5);
    const double rate = (ahead - behind) / kBinArc * omega;
    double dist = std::fabs(static_cast<double>(deepestBin(drop)) + 0.5 - pos);
    if (dist > static_cast<double>(kFlatBins) * 0.5)
        dist = static_cast<double>(kFlatBins) - dist;
    const double alignment = js::max(0.0, 1.0 - dist / js::max(0.75, halfBins));
    return {std::isfinite(here) ? here : 0.0, std::isfinite(rate) ? rate : 0.0, alignment};
}

double FlatSpot::peakPhase() const {
    return (static_cast<double>(deepestBin(drop)) + 0.5) * kBinArc;
}

} // namespace lcd::v4
