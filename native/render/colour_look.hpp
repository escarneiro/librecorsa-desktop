#pragma once

#include "render/daylight.hpp"

#include <array>

namespace lcd {

/// Small changes to the picture's colours: dusk's warm lights over cool shadows, night's cold, the greyness
/// of clouds and rain (the web version's grade-lut.ts, without the looks of three of its circuits, which only
/// LibreCorsa has). All 0 on a clear day. As colour_look.glsl has it.
struct ColourLook {
    std::array<float, 3> shadows{};
    float warmth = 0.0F;
    std::array<float, 3> highlights{};
    float tint = 0.0F;
    float saturation = 0.0F;
    float lift = 0.0F;
    std::array<float, 2> unused{};

    bool operator==(const ColourLook&) const = default;
};

ColourLook colourLook(const SkyMoment& moment);

} // namespace lcd
