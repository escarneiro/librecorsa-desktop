#pragma once

#include "core/vector3.hpp"

#include <cstddef>
#include <span>

namespace lcd {

enum class Surface { Road, Kerb, Sausage, Runoff, PitLane, Grass, Gravel };

/// The ground at one place
struct GroundHit {
    double height = 0.0;
    /// One metre long, out of the ground
    Vector3 normal{0.0, 1.0, 0.0};
    Surface surface = Surface::Road;
    /// Times the tyres'
    double grip = 1.0;
};

struct GroundPoint {
    double x = 0.0;
    double z = 0.0;
};

/// What the car drives on
class Ground {
public:
    virtual ~Ground() = default;

    /// The highest ground at a place, but none above `from`. False, and `hit` as it was, when there is none.
    virtual bool at(GroundPoint place, double from, GroundHit& hit) = 0;

    /// `at` for several places close together, which some grounds can answer quicker at once. Returns bit i
    /// set when place i has ground. From place `full` on only the height is sure to be set.
    virtual unsigned atEach(std::span<const GroundPoint> places, double from, std::span<GroundHit> hits,
                            [[maybe_unused]] std::size_t full) {
        unsigned found = 0;
        for (std::size_t i = 0; i < places.size(); i++)
            if (at(places[i], from, hits[i]))
                found |= 1u << i;
        return found;
    }

    /// Without texture or edges, so that one place tells all of what is under a tyre
    virtual bool smooth() const { return false; }
};

} // namespace lcd
