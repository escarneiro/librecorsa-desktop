#pragma once

#include "content/car_lamps.hpp"
#include "content/tyre_seating.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace lcd {

// What model.glsl's shaders are told of a part, for the one car as for many

inline constexpr std::uint32_t kNoBones = 0xFFFFFFFF;
inline constexpr std::uint32_t kNoTyre = 0xFFFFFFFF;

/// Its `glows`
inline std::uint32_t glowsThrough(PartGlow::Through through) {
    switch (through) {
    case PartGlow::Through::Emissive:
        return 1;
    case PartGlow::Through::Colour:
        return 2;
    case PartGlow::Through::Nothing:
        return 3;
    case PartGlow::Through::Unlit:
        return 4;
    }
    return 0;
}

/// Its TyreShape
using TyreShapeConstants = std::array<std::array<float, 4>, 10>;

/// And its `look` and `fit`
struct PartTyre {
    TyreShapeConstants shape;
    std::array<float, 4> look;
    std::array<float, 4> fit;
};

inline PartTyre tyreConstants(const ShapedPart& tyre) {
    const auto four = [](double x, double y, double z, double w) {
        return std::array{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z),
                          static_cast<float>(w)};
    };
    const TyreShape& shape = tyre.shape;
    const std::array all{shape.turn,        shape.section,     shape.lean,       shape.road,
                         shape.acrossBelow, shape.acrossAbove, shape.acrossEnds, shape.alongBelow,
                         shape.alongAbove,  shape.alongEnds};
    PartTyre out{};
    for (std::size_t i = 0; i < all.size(); i++)
        std::ranges::transform(all[i], out.shape[i].begin(), [](double v) { return static_cast<float>(v); });
    out.look = four(tyre.look.worn, tyre.look.hot, tyre.look.grained, tyre.look.blistered);
    out.fit = four(tyre.radius, tyre.halfWidth, tyre.look.pickedUp, 0.0);
    return out;
}

} // namespace lcd
