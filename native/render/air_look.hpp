#pragma once

#include "render/daylight.hpp"

#include <array>

/// How the weather and the hour change the physical sky and the haze of its air: the web's `skyLookFor`
/// (physical-sky-look.ts), without its clouds

namespace lcd {

/// The physical sky, as air.glsl has it
struct AirLook {
    /// Where the sun really is, under the horizon too; and in the fourth number the sky's brightness
    std::array<float, 4> toSun;
    /// Of the eye, in kilometres
    float height;
    float veil;
    float deck;
    float deckLight;
    float night;
    float stars;
    /// 1 with the sun itself, 0 with only the glow around it
    float sunDisc;
    float unused;
};
/// @param height of the eye (m)
AirLook airLook(const SkyMoment& moment, double height);
/// For the picture that surfaces reflect: without the sun, which lights by itself, and the stars
AirLook airAround(const SkyMoment& moment);

/// What the air puts between the eye and far things, as air.glsl has it
struct HazeLook {
    std::array<float, 4> toSun;
    float height;
    float strength;
    float grey;
    float unused;
};
HazeLook hazeLook(const SkyMoment& moment, double height);

} // namespace lcd
