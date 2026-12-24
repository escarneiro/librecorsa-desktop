#pragma once

#include "core/vector3.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <span>
#include <vector>

namespace lcd {

/// A soft puff of smoke or dust as it starts
struct Puff {
    Vector3 at;
    /// m/s
    Vector3 speed;
    /// Across at first and at the end (m), before chance has its say
    double starts = 0.0;
    double ends = 0.0;
    /// Seconds
    double life = 1.0;
    /// Linear
    std::array<double, 3> colour{};
    /// At its thickest
    double alpha = 0.0;
};

/// As it is drawn, facing the camera
struct SeenPuff {
    std::array<float, 3> at{};
    float size = 0.0F;
    std::array<float, 3> colour{};
    float alpha = 0.0F;
    /// Turned by this in the picture (rad)
    float turn = 0.0F;
};

/// The puffs in the air: they slow down, spread and thin out (the web's `spawnPuff` and `stepParticles`,
/// visual-fx.ts)
class PuffDrift {
public:
    /// At once; past it new ones take the place of others, and those past it go
    void setMost(std::size_t most);
    /// @param random from 0 up to 1
    void add(const Puff& puff, const std::function<double()>& random);
    void advance(double seconds);
    void clear() { puffs_.clear(); }

    /// As they were after the last `advance`
    std::span<const SeenPuff> seen() const { return seen_; }

private:
    struct Flying {
        Vector3 at;
        Vector3 speed;
        double starts;
        double ends;
        double life;
        double age;
        double alpha;
        double turn;
        double turning;
        std::array<double, 3> colour;
    };

    std::size_t most_ = 360;
    std::size_t next_ = 0;
    std::vector<Flying> puffs_;
    std::vector<SeenPuff> seen_;
};

} // namespace lcd
