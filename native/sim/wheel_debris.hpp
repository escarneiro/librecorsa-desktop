#pragma once

#include "sim/chunk_flight.hpp"
#include "sim/puff_drift.hpp"
#include "sim/tyre_marks.hpp"

#include <functional>

namespace lcd {

/// What one wheel throws up off the road (the web's WheelDebris, offtrack-debris.ts): stones and pale dust
/// from gravel; clods, blades and brown dust from dry grass, and mud from a wet one; and a faint dust from
/// under a tyre that slides hard on paved ground beside the road
class WheelDebris {
public:
    struct Wheel {
        // In the world
        double x = 0.0;
        double z = 0.0;
        /// The ground's height under it
        double ground = 0.0;
        Under on = Under::Nothing;
        /// How its place on the ground moves (m/s)
        double speedX = 0.0;
        double speedZ = 0.0;
        /// The car's way over the ground, one long
        double aheadX = 0.0;
        double aheadZ = 1.0;
        /// How hard the tyre slides, 0 to 1
        double slide = 0.0;
        /// How much faster the tread goes than it rolls (m/s)
        double spin = 0.0;
    };
    /// Of all there could be, 0 to 1
    struct Rates {
        double small = 1.0;
        /// Stones, clods and mud
        double chunks = 1.0;
    };
    /// Where they go
    class Sink {
    public:
        virtual void add(const Chunk& chunk) = 0;
        virtual void add(const Puff& puff) = 0;

    protected:
        ~Sink() = default;
    };

    /// @param wet how wet the ground is, 0 to 1
    /// @param random from 0 up to 1
    void advance(const Wheel& wheel, double seconds, double wet, const Rates& rates,
                 const std::function<double()>& random, Sink& sink);
    void reset() { *this = {}; }

private:
    // What is still to come of each: the rates hold at any frame rate
    double chunks_ = 0.0;
    double blades_ = 0.0;
    double puffs_ = 0.0;
};

} // namespace lcd
