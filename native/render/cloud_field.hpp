#pragma once

#include "render/cloud_cascades.hpp"
#include "render/cloud_recipe.hpp"

#include <array>
#include <cstddef>
#include <span>

/// What the clouds' shaders look up, as cloud_field.glsl has it (std140)

namespace lcd {

struct CloudField {
    struct Layer {
        float from, to, density, shape, detail, power, bias, soft;
    };
    std::array<Layer, kCloudLayers> layers;
    /// From the world to the globe, row by row; and in the fourth number where the shapes start
    std::array<std::array<float, 4>, 3> globe;
    /// Where their detail starts; and how far the shapes have been carried down (m)
    std::array<float, 4> detail;
    /// Repeats, where it starts, and how much of it is clouds
    std::array<float, 4> pattern;
    /// The lowest and the highest cloud (m), and those of the layers that throw shadows
    std::array<float, 4> heights;
    std::array<float, 4> throwing;
    std::array<float, 4> toSun;
};
/// @param drifted how far the pattern has gone since the session began (repeats)
CloudField cloudField(const CloudRecipe& recipe, const CloudSky& sky, const std::array<double, 2>& drifted,
                      const std::array<float, 4>& toSun);

/// How the preset draws them
enum class CloudDetail { None, Medium, High };

/// How finely they are looked through
struct CloudCare {
    float steps;
    float shortest;
    float farthest;
    float leastLeft;
    float toSun;
    float toGround;
    float detailed;
    float unused;
};
/// From the eye, and from the sun for their shadows
CloudCare cloudCare(CloudDetail detail);
CloudCare sunCare(CloudDetail detail);
/// How many of the maps from the sun there are
std::size_t cloudMapCount(CloudDetail detail);
/// The clouds' pixels for each of the scene's, per side
double cloudScale(CloudDetail detail);

/// Where those maps lie
struct CloudMaps {
    struct Map {
        std::array<float, 4> place;
        std::array<float, 4> span;
    };
    /// And how many there are
    std::array<float, 4> right;
    std::array<float, 4> up;
    std::array<float, 4> eye;
    std::array<float, 4> ahead;
    std::array<Map, kCloudCascades> maps;
};
CloudMaps cloudMaps(const CloudCascades& cascades, const Camera& camera, std::size_t count);

/// The noise that they are made of (tools/cloud-march-reference.ts), a byte for each number
struct CloudNoise {
    static constexpr std::size_t kShapeSize = 128;
    static constexpr std::size_t kDetailSize = 32;
    static constexpr std::size_t kPatternSize = 512;

    std::span<const std::byte> shape;
    std::span<const std::byte> detail;
    /// Four numbers to a texel, one for each layer
    std::span<const std::byte> pattern;
};
CloudNoise cloudNoise();

} // namespace lcd
