#pragma once

#include "sim/wipers.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/// Rain on glass, as the web's windscreen-water.ts has it: the drops that can be told apart, and the film of
/// fine beads between them
namespace lcd {

/// How fast glass dries that last saw water this long ago
struct GlassDrying {
    /// Of every drop's radius, each second (m)
    double drops = 0.0;
    /// Of the film, each second
    double film = 0.0;
};
GlassDrying glassDrying(double secondsDry);

/// What pulls at the drops, along the glass (m/s²): the car's own acceleration and its weight; and how fast
/// the air goes over it (m/s)
struct DropForces {
    double across = 0.0;
    double up = 0.0;
    double air = 0.0;
};

struct GlassDrop {
    /// From the glass's lower corner, across and up (m)
    float x = 0.0F;
    float y = 0.0F;
    float radius = 0.0F;
    /// m/s
    float alongX = 0.0F;
    float alongY = 0.0F;
    /// How hard it holds on to the glass, about 1
    float pin = 0.0F;
    /// Since it last left a bead behind (m)
    float ran = 0.0F;
};

/// Drops on a rectangle of glass. They land, grow, break loose when they are heavy enough, run, swallow what
/// is in their way and leave beads behind; wiper blades push them along.
class GlassDrops {
public:
    /// A visor's are out of focus: they are blown away from its middle and leave nothing behind
    enum class On { Windscreen, Visor };
    /// @param most drops at once
    GlassDrops(On on, std::size_t most, double width, double height);

    /// m; at least a few centimetres
    void resize(double width, double height);
    void clear() { drops_.clear(); }
    double width() const { return width_; }
    double height() const { return height_; }
    std::size_t most() const { return most_; }
    std::span<const GlassDrop> drops() const { return drops_; }
    /// Whether one runs faster than this (m/s)
    bool anyFasterThan(double speed) const;

    /// @param landing how many new drops land; a part of one by chance
    /// @param size of those, against rain's
    /// @param sweep what the blades crossed meanwhile, or null. In no time, that is all that happens.
    /// @param dries what every drop's radius loses each second (m)
    void step(double seconds, double landing, double size, const DropForces& forces, const WiperSweep* sweep,
              double dries = 0.0);

private:
    double chance();
    bool add(double x, double y, double radius);
    void absorb(std::size_t into, double x, double y, double radius);
    void sort();
    /// One that overlaps this circle, other than `self`, among those there were when last sorted
    std::size_t overlapping(double x, double y, double radius, std::size_t self) const;
    void run(std::size_t i, double seconds, const DropForces& forces, std::size_t sorted);
    void wipe(const BladeArc& arc);
    /// Without those that dried up, ran off the glass or were swallowed
    void tidy(double fineDries, double dries);
    void append(const GlassDrop& drop);

    On on_;
    std::size_t most_;
    double width_ = 0.0;
    double height_ = 0.0;
    std::vector<GlassDrop> drops_;
    std::vector<bool> gone_;
    std::uint32_t seed_ = 1234567;
    // They lie in square cells, one after the other in `inCells_`; a cell's begin at `cellStart_`
    double cell_ = 1.0;
    std::size_t columns_ = 1;
    std::size_t rows_ = 1;
    std::vector<std::size_t> cellStart_;
    std::vector<std::size_t> cellNext_;
    std::vector<std::size_t> cellOf_;
    std::vector<std::size_t> inCells_;
};

/// How wet each patch of a windscreen is, for the beads that are too fine to be followed
class GlassFilm {
public:
    /// @param cell a patch's side (m)
    GlassFilm(double width, double height, double cell);

    void resize(double width, double height, double cell);
    void clear();
    std::size_t columns() const { return columns_; }
    std::size_t rows() const { return rows_; }

    /// @param gains, loses each second, as a share of wholly wet
    /// @param sweep where the blades wiped, or null
    void step(double seconds, double gains, double loses, const WiperSweep* sweep);

    /// Row by row from the lower corner: how wet, 0 to 255, and over that how often it was wiped (mod 256),
    /// so that other beads form afterwards
    std::span<const std::uint32_t> patches() const { return patches_; }
    /// Ready for patches(), and works out wettest()
    void pack();
    /// Of the patches last packed
    double wettest() const { return wettest_; }

private:
    /// From a blade's pivot to each patch
    struct Polar {
        std::array<double, 2> pivot;
        std::vector<float> distance;
        std::vector<float> angle;
    };
    const Polar& from(const std::array<double, 2>& pivot);

    double width_ = 0.0;
    double height_ = 0.0;
    double cell_ = 0.0;
    std::size_t columns_ = 0;
    std::size_t rows_ = 0;
    std::vector<float> wet_;
    std::vector<std::uint8_t> wiped_;
    std::vector<std::uint32_t> patches_;
    std::vector<Polar> polar_;
    double wettest_ = 0.0;
};

} // namespace lcd
