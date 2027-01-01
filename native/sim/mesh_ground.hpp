#pragma once

#include "sim/cell_grid.hpp"
#include "sim/ground.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

/// The name of the layer that is the run-off between the pit road and the lap (`GroundHit::pitMargin`)
inline constexpr const char* kPitMarginName = "Track_Surface_Pitlane_Margin";

/// One surface of a circuit's model
struct GroundLayer {
    std::string name;
    /// Three for each triangle, in the world
    std::vector<Vector3> corners;
    /// For each corner the place in the texture, along the surface and across it. The bumps follow it:
    /// without any, or where all are 0, there are none.
    std::vector<std::array<float, 2>> texture;
    /// Metres along the surface that the texture covers once
    double textureLength = 6.0;

    /// Without one it is road, and names no surface to others
    std::optional<Surface> surface;
    /// In place of the surface's; not for run-off
    std::optional<double> grip;
    /// In place of the surface's `highest`
    std::optional<double> highest;

    /// The coarse road made for the physics: carries the car where no finer surface does
    bool coarseRoad = false;
    /// The ground wherever it lies, whatever is just over or under it; only kerbs still count
    bool overrides = false;
    /// The ground only where there is no other within a metre under it
    bool fallback = false;
};

/// The triangles of a circuit's model. The car drives on the highest road, run-off, pit lane or gravel, and
/// on the kerbs on top of it. The highest layer within 5 cm of that says what the surface is. It remembers
/// nothing, so threads can share it.
class MeshGround : public Ground {
public:
    /// `fitted` is for circuits whose surfaces were made to meet the road's edge: the grass carries cars as
    /// the road does, and a kerb counts from 5 cm under the road on. Throws std::runtime_error when the
    /// layers are spread too far.
    MeshGround(const std::vector<GroundLayer>& layers, const SurfaceTable& surfaces, bool fitted = false);

    bool at(GroundPoint place, double from, GroundHit& hit) override;
    bool atOnce() const override { return true; }
    unsigned atEach(std::span<const GroundPoint> places, double from, std::span<GroundHit> hits,
                    std::size_t full) override;
    /// What the kerbs stand on
    bool withoutKerbs(GroundPoint place, double from, GroundHit& hit) const override;
    double tallestKerb() const override { return tallestKerb_; }

    const std::string& layerName(std::size_t layer) const { return layers_[layer].name; }

    /// The ground as physics V4 reads it, for good: the game hands it over in a format of its own (LCTG),
    /// which keeps each layer's numbers as 32-bit floats, and V4's sine is `core/exact_math`'s, not the web's
    void asV4();

private:
    struct Layer {
        std::string name;
        Surface surface;
        double grip;
        SurfaceTraits traits;
        bool raised;
        bool named;
        bool drivable;
        bool coarseRoad;
        bool overrides;
        bool fallback;
        bool pitMargin;
        /// 0 without bumps
        double textureLength;
    };
    struct Triangle {
        std::array<std::array<float, 3>, 3> corners;
        std::uint32_t layer;
        /// Whether it is steeper than a wall may be, or has no area
        bool ignored;
    };
    /// Only looked up for the triangle that a tyre stands on
    struct Skin {
        std::array<std::array<float, 3>, 3> normals{};
        std::array<std::array<float, 2>, 3> texture{};
    };
    /// A triangle under or over a place: u and v are the shares of its second and third corner there
    struct Candidate;
    struct Candidates;

    void shape(const std::vector<Vector3>& corners);
    void offer(Candidates& candidates, std::uint32_t triangle, double u, double v, double height) const;
    bool resolve(const Candidates& candidates, GroundHit& hit, bool full, bool kerbs) const;
    Candidates scan(GroundPoint place, double from) const;
    double bump(const Candidate& candidate) const;
    const Layer& layerOf(std::uint32_t triangle) const { return layers_[triangles_[triangle].layer]; }

    bool fitted_;
    bool exact_ = false;
    double tallestKerb_;
    std::vector<Layer> layers_;
    std::vector<Triangle> triangles_;
    std::vector<Skin> skins_;
    std::optional<CellGrid> grid_;
};

} // namespace lcd
