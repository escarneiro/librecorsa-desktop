#pragma once

#include "sim/track.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace lcd {

/// Where water stands on a circuit's road in the picture (the web's puddleReliefGrid): where the tyres find
/// it deeper (`puddleShare`), and in the hollows of the road's own surface.
struct Puddles {
    /// Across the road and its gutters
    static constexpr std::size_t kStrips = 24;
    /// The road's samples that this looks at are at least this far apart (m)
    static constexpr double kStep = 3.0;

    /// Those samples, by their number
    std::vector<std::size_t> samples;
    /// How far to each side of the centreline the strips reach at each of them (m)
    std::vector<float> halfWidths;
    /// For each sample its strips from the left: 0 sheds water, 1 holds it
    std::vector<float> strips;
    /// Whether the road's end leads to its start
    bool closed = false;
};

Puddles findPuddles(std::span<const TrackSample> road);

/// How high the puddles stand with this much water on the road (mm): 0 for none, 1 at their fullest
double standingWater(double water);

} // namespace lcd
