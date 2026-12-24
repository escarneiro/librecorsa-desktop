#pragma once

#include <array>
#include <optional>

/// The light outdoors by the sun's place and the weather: the web's golden-hour-environment.ts
/// (`setConditions`) with its classic sky. Colours are linear, directions in the world.

namespace lcd {

/// What the light depends on
struct SkyMoment {
    // The sun's place, in degrees: over the horizon, and from the world's +z towards +x
    double elevation = 14.0;
    double azimuth = 127.0;
    // From 0 to 1. Clouds only dim the light so far, and aren't drawn
    double cloud = 0.0;
    double rain = 0.0;

    bool operator==(const SkyMoment&) const = default;
};

/// The light on the scene, as daylight.glsl has it. The fourth number is only used where it says so.
struct Daylight {
    /// The sun, or by night the moon, never under the horizon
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
    /// Of the light that the pictures of the surroundings give
    float surroundings;
    std::array<float, 2> unused;
};

/// The sky itself, as sky.glsl has it
struct SkyLook {
    /// Where the sun really is, under the horizon too; and in the fourth number the sky's brightness
    std::array<float, 4> toSun;
    float turbidity;
    float rayleigh;
    // The night's glow and its stars, and how far rain greys the sky: 0 to 1
    float night;
    float stars;
    float veil;
    std::array<float, 3> unused;
};

struct SkyLight {
    Daylight light;
    SkyLook sky;
    /// The light that the ground gives back, for the picture that surfaces reflect
    std::array<float, 4> ground;
};
SkyLight skyLight(const SkyMoment& moment);

/// 0 by day and until the sun is 3 degrees under the horizon, 1 from 13 degrees under
double nightShare(double elevation);

/// When what surfaces reflect of the sky needs making again: as the sun has moved on, but not in every frame
class SkyRenewal {
public:
    /// To be asked in every frame; the picture is taken as made once this says so
    /// @param seconds since the last frame
    bool due(const SkyMoment& now, double seconds);

private:
    SkyMoment made_;
    /// Since then
    std::optional<double> seconds_;
};

} // namespace lcd
