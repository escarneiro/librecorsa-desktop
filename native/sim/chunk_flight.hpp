#pragma once

#include "core/vector3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace lcd {

/// Something thrown up from the ground
struct Chunk {
    enum class Kind : std::uint8_t { Stone, Clod, Blade };
    Kind kind = Kind::Stone;
    Vector3 at;
    /// m/s
    Vector3 speed;
    /// The ground's height where it comes from
    double ground = 0.0;
    /// From its middle (m)
    double size = 0.0;
    /// Linear
    std::array<double, 3> colour{};
    /// How much of its speed it bounces up with
    double bounce = 0.0;
    /// How quickly the air slows it (1/s)
    double drag = 0.0;
    /// Seconds
    double life = 1.0;
};

/// As it is drawn: rockCorners(), made this large along each of its axes, turned and put there
struct SeenChunk {
    std::array<float, 3> at{};
    std::array<float, 3> size{};
    /// A quaternion
    std::array<float, 4> turn{};
    std::array<float, 3> colour{};
};

/// A small rough stone about a metre from its middle: every three corners a flat side
struct RockCorner {
    std::array<float, 3> at;
    std::array<float, 3> normal;
};
std::vector<RockCorner> rockCorners();

/// The chunks in the air and on the ground: they fly, bounce, roll, lie still and shrink away (the web's
/// DebrisPool, debris-pool.ts)
class ChunkFlight {
public:
    /// At once; past it new ones take the place of others, and those past it go
    void setMost(std::size_t most);
    /// @param random from 0 up to 1
    void add(const Chunk& chunk, const std::function<double()>& random);
    void advance(double seconds);
    void clear() { chunks_.clear(); }

    /// As they were after the last `advance`
    std::span<const SeenChunk> seen() const { return seen_; }

private:
    /// In single precision, as the web keeps them
    struct Flying {
        std::array<float, 3> at;
        std::array<float, 3> speed;
        std::array<float, 4> turn;
        /// About an axis, as long as it is fast (rad/s)
        std::array<float, 3> tumble;
        std::array<float, 3> colour;
        float ground;
        float size;
        float age;
        float life;
        float bounce;
        float drag;
        Chunk::Kind kind;
    };
    static void move(Flying& chunk, double seconds);
    static SeenChunk look(const Flying& chunk, double age);

    std::size_t most_ = 256;
    std::size_t next_ = 0;
    std::vector<Flying> chunks_;
    std::vector<SeenChunk> seen_;
};

} // namespace lcd
