#pragma once

#include "sim/ground.hpp"
#include "sim/track.hpp"

#include <optional>

namespace lcd {

/// The ground that a circuit's `track_data.json` describes: the road, kerbs along its edges, and run-off,
/// gravel and grass beside it. For circuits without a model, as the Test Pad.
/// It remembers where it was last asked, to find the next place sooner: each car needs its own.
class TrackGround : public Ground {
public:
    /// `track` must outlive this
    explicit TrackGround(const Track& track) : track_(track) {}

    bool at(GroundPoint place, double from, GroundHit& hit) override;
    bool smooth() const override { return true; }

private:
    const Track& track_;
    std::optional<double> last_;
};

} // namespace lcd
