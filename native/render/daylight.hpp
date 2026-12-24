#pragma once

#include <array>

namespace lcd {

/// The light outdoors, as daylight.glsl has it. Directions are in the world, colours linear. The fourth
/// number is only used where it says so.
struct Daylight {
    std::array<float, 4> toSun;
    /// On a surface that faces the sun
    std::array<float, 4> sun;
    /// A little more on what faces up and what faces down, besides what comes from the picture of the sky
    std::array<float, 4> fromAbove;
    std::array<float, 4> fromBelow;
    /// What far things fade into, and how quickly: in the fourth number, its strength per metre
    std::array<float, 4> haze;
    /// How bright the picture is made
    float exposure;
    std::array<float, 3> unused;
};

/// The web version's clear evening, with the sun 14 degrees up: what its golden-hour-environment.ts comes to
Daylight goldenHour();
/// Over the horizon
double sunElevationDeg(const Daylight& light);

} // namespace lcd
