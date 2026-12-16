#pragma once

namespace lcd {

/// How hard and how often the road's shape hits a tyre, from its load against the load's own mean (the web's
/// `kerb-hits.ts`). What the steering and the gamepad's motors make of kerbs.
struct KerbHits {
    // N
    double load = 0.0;
    double mean = 0.0;
    /// The load over its mean, 0 in the air
    double hit = 0.0;
    /// Mean of its square, over a few hits
    double power = 0.0;
    /// Hz
    double rate = 0.0;
    // Seconds since the last hit that counts for the rate, and whether the load has fallen back since
    double sinceHit = 1.0;
    bool armed = true;
    // The same for hits hard enough to feel, and how many have come one after another
    double sinceFelt = 1.0;
    double feltInRow = 0.0;
    bool feltArmed = true;
};

/// `rest` is the tyre's load at rest
void stepKerbHits(KerbHits& hits, double load, bool grounded, double rest, double step);

/// From 0 on asphalt to 1 on a hard kerb. One bump alone doesn't count.
double kerbFeel(const KerbHits& hits, double rest);

} // namespace lcd
