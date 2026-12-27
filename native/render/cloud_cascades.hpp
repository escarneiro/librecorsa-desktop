#pragma once

#include "render/camera.hpp"

#include <array>
#include <cstddef>

namespace lcd {

/// Three maps of how much cloud the sun shines through, each around a farther part of what the camera sees:
/// CascadedShadowMaps of the web's clouds library. In WebGL the web takes the picture's nearest for its
/// farthest, and its maps end some centimetres from the camera; these are as its WebGPU version has them.
constexpr std::size_t kCloudCascades = 3;

struct CloudCascade {
    /// The map's middle, along CloudCascades' two axes, and from there to its sides (m)
    std::array<double, 2> middle{};
    double radius = 0.0;
    /// Between which distances from the camera it is used, as shares of kCloudShadowReach from
    /// kCloudShadowNear
    double begin = 0.0;
    double end = 0.0;
};
struct CloudCascades {
    // The maps' own directions in the world: across, up, and towards the sun
    std::array<double, 3> right{};
    std::array<double, 3> up{};
    std::array<double, 3> toSun{};
    std::array<CloudCascade, kCloudCascades> maps;
};

/// The web's camera shows nothing nearer or farther (m)
constexpr double kCloudShadowNear = 0.12;
constexpr double kCloudShadowReach = 5500.0;
constexpr std::size_t kCloudShadowSize = 256;

/// @param toSun one metre long
/// @param count how many of the maps there are; the last of them reaches to the end
CloudCascades cloudCascades(const Camera& camera, float aspect, const std::array<double, 3>& toSun,
                            std::size_t count);

} // namespace lcd
