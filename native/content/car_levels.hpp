#pragma once

#include "content/model.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace lcd {

/// Plainer geometry for the other cars, which are many and mostly far away: fewer triangles between the same
/// vertices, so that paint, tyres and lamps are as they were (the web's src/lib/render/car-lod.ts, and in place of
/// its car-far-lod.ts)
struct CarLevels {
    /// Of one of a mesh's parts, as MeshPart::indices
    struct Part {
        /// From some 45 m on; none for a part that has few triangles as it is
        std::optional<std::vector<std::uint32_t>> middle;
        /// Where the whole car is a few pixels wide. Empty for what is too small to be seen there
        std::vector<std::uint32_t> far;
    };
    /// As Model::meshes and Mesh::parts
    std::vector<std::vector<Part>> meshes;
};

/// Takes a while. Doesn't change the model.
CarLevels carLevels(const Model& model);

/// Those of a part from the middle distance on
/// @param share of its triangles that is kept
/// @returns none if it isn't worth it
std::optional<std::vector<std::uint32_t>> plainer(const MeshPart& part, double share);

/// What is left of the triangles of a car
struct LevelSizes {
    std::size_t whole = 0;
    std::size_t middle = 0;
    std::size_t far = 0;
};
LevelSizes sizesOf(const Model& model, const CarLevels& levels);

} // namespace lcd
