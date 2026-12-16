#include "sim/kerb_hits.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

// Seconds. The load is smoothed first, as a hub shaking on its tyre isn't the road.
constexpr double kLoadLag = 0.002;
constexpr double kMeanLag = 0.02;
constexpr double kPowerLag = 0.06;
/// Hits further apart are single ones
constexpr double kHold = 0.25;

// Shares of the load at rest
constexpr double kCounts = 0.15;
constexpr double kIsFelt = 0.25;
constexpr double kFull = 0.5;
/// Of the most, which already feels like it
constexpr double kFullFeel = 0.8;

} // namespace

void stepKerbHits(KerbHits& hits, double load, bool grounded, double rest, double step) {
    hits.load += (load - hits.load) * (1.0 - js::exp(-step / kLoadLag));
    hits.mean += (hits.load - hits.mean) * (1.0 - js::exp(-step / kMeanLag));
    hits.hit = grounded ? hits.load - hits.mean : 0.0;
    hits.power += (hits.hit * hits.hit - hits.power) * (1.0 - js::exp(-step / kPowerLag));
    hits.sinceHit += step;
    hits.sinceFelt += step;
    if (hits.hit < 0.0)
        hits.feltArmed = true;
    if (hits.feltArmed && hits.hit > kIsFelt * rest) {
        hits.feltArmed = false;
        hits.feltInRow = hits.sinceFelt < kHold ? hits.feltInRow + 1.0 : 1.0;
        hits.sinceFelt = 0.0;
    }
    if (hits.hit < 0.0)
        hits.armed = true;
    if (hits.armed && hits.hit > kCounts * rest) {
        hits.armed = false;
        const double rate = 1.0 / js::max(hits.sinceHit, 1e-3);
        hits.rate = hits.sinceHit < kHold ? (hits.rate > 0.0 ? 0.6 * hits.rate + 0.4 * rate : rate) : 0.0;
        hits.sinceHit = 0.0;
    } else if (hits.sinceHit > kHold) {
        hits.rate = 0.0;
    }
}

double kerbFeel(const KerbHits& hits, double rest) {
    if (!(hits.feltInRow >= 2.0 && hits.sinceFelt < kHold))
        return 0.0;
    const double level = rest > 0.0 ? js::min(1.5, std::sqrt(hits.power) / (kFull * rest)) : 0.0;
    return js::min(1.0, level / kFullFeel);
}

} // namespace lcd
