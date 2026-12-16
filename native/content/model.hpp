#pragma once

#include "content/image.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd {

/// Column by column, as glTF, Three.js and Vulkan's shaders have them. The last column is the position.
using Matrix = std::array<double, 16>;

Matrix multiply(const Matrix& a, const Matrix& b);

struct Vertex {
    std::array<float, 3> position;
    std::array<float, 3> normal;
    /// From the picture's top left
    std::array<float, 2> uv;
};

/// Triangles of one material
struct MeshPart {
    std::vector<Vertex> vertices;
    /// Three for each triangle, all within `vertices`
    std::vector<std::uint32_t> indices;
    /// In Model::materials; nothing for glTF's plain white
    std::optional<std::size_t> material;
};

struct Mesh {
    std::string name;
    std::vector<MeshPart> parts;
};

enum class Wrap { Repeat, Mirror, Clamp };

struct Texture {
    /// In Model::images
    std::size_t image = 0;
    Wrap wrapU = Wrap::Repeat;
    Wrap wrapV = Wrap::Repeat;
    /// Blend neighbouring pixels, rather than take the nearest
    bool smooth = true;
    /// Use smaller copies of the picture from afar
    bool mipmaps = true;
};

enum class AlphaMode { Opaque, Mask, Blend };

/// A glTF material, with the extensions our cars use. Textures are places in Model::textures.
struct Material {
    std::string name;
    std::array<double, 4> baseColor{1.0, 1.0, 1.0, 1.0};
    double metallic = 1.0;
    double roughness = 1.0;
    std::array<double, 3> emissive{0.0, 0.0, 0.0};
    double normalScale = 1.0;
    double occlusionStrength = 1.0;
    /// How much of a non-metal's reflection is there, and its colour. May be well over 1.
    double specular = 1.0;
    std::array<double, 3> specularColor{1.0, 1.0, 1.0};
    double clearcoat = 0.0;
    double clearcoatRoughness = 0.0;
    AlphaMode alphaMode = AlphaMode::Opaque;
    /// For AlphaMode::Mask: less than this is a hole
    double alphaCutoff = 0.5;
    bool doubleSided = false;

    std::optional<std::size_t> baseColorTexture;
    std::optional<std::size_t> metallicRoughnessTexture;
    std::optional<std::size_t> normalTexture;
    std::optional<std::size_t> occlusionTexture;
    std::optional<std::size_t> emissiveTexture;
};

struct Node {
    std::string name;
    /// From this node's space to its parent's
    Matrix local;
    /// Parents come in any order, but there are no circles
    std::optional<std::size_t> parent;
    std::optional<std::size_t> mesh;
    /// What the car's converter noted here, such as where the wheels are: JSON, or empty
    std::string extras;
};

struct Model {
    std::vector<Node> nodes;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    std::vector<Texture> textures;
    std::vector<Image> images;
    /// glTF extensions the file would like but can do without, and which we don't know
    std::vector<std::string> ignoredExtensions;

    /// From each node's space to the model's
    std::vector<Matrix> worldMatrices() const;
};

/// Reads a GLB file: glTF 2.0 in one piece, with meshopt compression or without.
/// Safe with damaged and hostile files, as mods come from anywhere.
/// @throws std::runtime_error when it can't be read, or needs something we don't have
Model parseModel(std::span<const std::byte> glb);
Model loadModel(const std::filesystem::path& file);

} // namespace lcd
