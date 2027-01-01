#pragma once

#include "core/vector3.hpp"
#include "sim/surface.hpp"

#include <cstddef>
#include <limits>
#include <span>

namespace lcd {

/// The ground at one place
struct GroundHit {
    double height = 0.0;
    /// One metre long, out of the ground
    Vector3 normal{0.0, 1.0, 0.0};
    Surface surface = Surface::Road;
    /// Times the tyres'. Not always that of its traits: a circuit may say otherwise of one stretch.
    double grip = 1.0;
    SurfaceTraits traits = kUsualSurfaces[Surface::Road];
    /// Which of the ground's layers names the surface, if it has any (`MeshGround`)
    std::size_t layer = 0;
    /// The run-off between the pit road and the lap's edge: a car on its way out of the pits may cross it
    bool pitMargin = false;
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

    /// It really answers `atEach` at once, not place by place
    virtual bool atOnce() const { return false; }

    /// `at`, but for the kerbs: what they stand on. Only a circuit's model knows
    virtual bool withoutKerbs(GroundPoint /*place*/, double /*from*/, GroundHit& /*hit*/) const { return false; }
    /// The tallest that a kerb may stand over it (m), where the circuit says so
    virtual double tallestKerb() const { return std::numeric_limits<double>::infinity(); }

    /// Without texture or edges, so that one place tells all of what is under a tyre
    virtual bool smooth() const { return false; }
};

/// Level ground without end, for tests and the garage
class FlatGround : public Ground {
public:
    explicit FlatGround(double height = 0.0, Surface surface = Surface::Road)
        : FlatGround(height, surface, kUsualSurfaces[surface].grip) {}
    FlatGround(double height, Surface surface, double grip)
        : hit_{.height = height, .surface = surface, .grip = grip, .traits = kUsualSurfaces[surface]} {}

    bool at(GroundPoint /*place*/, double from, GroundHit& hit) override {
        if (hit_.height > from)
            return false;
        hit = hit_;
        return true;
    }
    bool smooth() const override { return true; }

private:
    GroundHit hit_;
};

} // namespace lcd
