#pragma once

#include "render/daylight.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

/// Which clouds a session has, and how the weather changes them: the web's cloud-recipes.ts, and what it
/// makes of them in physical-sky-look.ts and in its clouds library (@takram/three-clouds)

namespace lcd {

enum class MidCloud { None, Altocumulus, Altostratus };
enum class HighCloud { None, Cirrus, Cirrostratus, Cirrocumulus };

/// Picked once for a session, by chance, but as its weather then makes likely
struct CloudRecipe {
    /// How often the pattern of cells fits on a side of the globe: the more, the smaller they are
    double repeat = 0.0;
    /// Where the pattern of cells and that of the shapes start (0 to 1)
    std::array<double, 2> offset{};
    std::array<double, 3> shapeOffset{};
    /// Where the clouds go without wind (radians from the world's +z towards +x)
    double calmDrift = 0.0;
    // Heights in metres, amounts from 0 to 1
    double cumulusBase = 0.0;
    double fairWeather = 0.0;
    double growth = 0.0;
    MidCloud mid = MidCloud::None;
    double midAltitude = 0.0;
    double midThickness = 0.0;
    double midAmount = 0.0;
    HighCloud high = HighCloud::None;
    double highAltitude = 0.0;
    double highAmount = 0.0;
    double deckBase = 0.0;
    /// How much of the sky is covered when it starts to close, and how broken it stays
    double deckOnset = 0.0;
    double deckLumps = 0.0;
};
CloudRecipe pickClouds(std::uint32_t seed, double cloud, double rain);

/// Clouds between two heights. One of no height isn't there.
struct CloudLayer {
    double altitude = 0.0;
    double height = 0.0;
    double density = 0.0;
    /// How much the shapes and their fine detail take away
    double shape = 1.0;
    double detail = 1.0;
    /// Of the pattern: how much of the sky the layer covers
    double exponent = 1.0;
    /// How high in the layer the clouds are widest, and how soft their edges are
    double bias = 0.35;
    double filter = 0.6;
    /// Throws shadows, on the other clouds and on the ground
    bool shadow = false;
};

/// Small cumulus, what is at middle heights, what is high, and the deck that covers everything
constexpr std::size_t kCloudLayers = 4;
struct CloudSky {
    double coverage = 0.0;
    std::array<CloudLayer, kCloudLayers> layers;

    /// Whether there are any clouds
    bool any() const;
};
/// Goes on without steps as the weather changes
CloudSky cloudSky(const CloudRecipe& recipe, double cloud, double rain);

/// The names of the clouds in the sky, the lowest first (`describeClouds`)
std::vector<std::string> cloudNames(const CloudRecipe& recipe, double cloud, double rain);

/// Heights in metres
struct CloudHeights {
    double lowest = 0.0;
    double highest = 0.0;
    /// Of the layers that throw shadows
    double shadowLowest = 0.0;
    double shadowHighest = 0.0;
};
CloudHeights cloudHeights(const CloudSky& sky);

/// Under this height nothing in the scene has clouds before it (m)
double underClouds(const CloudSky& sky);

/// From the world's directions to the globe's, on which the pattern lies, row by row
using ToGlobe = std::array<std::array<double, 3>, 3>;
const ToGlobe& toGlobe();

/// How far the pattern of cells goes in a second (repeats), so that the clouds follow the wind
/// @param wind near the ground, along the world's x and z (m/s): higher up it is stronger
std::array<double, 2> cloudDrift(const CloudRecipe& recipe, const std::array<double, 2>& wind);

/// How the hour and the weather light the clouds (`skyLookFor`)
struct CloudLook {
    /// Brings their light to the scene's brightness
    double brightness;
    double grey;
    /// What they get from the ground by night
    std::array<double, 3> nightGlow;
    /// How much darker their shadows make the ground: 0 to 1
    double groundShadow;
};
CloudLook cloudLook(const SkyMoment& moment);

} // namespace lcd
