#pragma once

#include "content/image.hpp"
#include "core/matrix.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd {

struct Vertex {
    std::array<float, 3> position;
    std::array<float, 3> normal;
    /// From the picture's top left
    std::array<float, 2> uv;
};

/// How a vertex follows the bones of a skin (a driver's suit): up to four, by how much
struct SkinnedVertex {
    /// In Skin::joints
    std::array<std::uint32_t, 4> joints;
    /// They add up to 1
    std::array<float, 4> weights;
};

/// What a vertex multiplies its material's colour by, and how much of it is there last: 65535 for 1
using VertexColour = std::array<std::uint16_t, 4>;

/// Triangles of one material
struct MeshPart {
    std::vector<Vertex> vertices;
    /// For each vertex, or empty where the file has none
    std::vector<SkinnedVertex> skinned;
    /// The same
    std::vector<VertexColour> colours;
    /// Three for each triangle, all within `vertices`
    std::vector<std::uint32_t> indices;
    /// In Model::materials; nothing for glTF's plain white
    std::optional<std::size_t> material;
    /// Which accessors it was read from, as Three.js's GLTFLoader keys them (`createPrimitiveKey`): parts with one key
    /// share one geometry there, even across meshes, so a change made to one reaches them all
    std::string geometry;
    /// How the file stores the positions (glTF's componentType, 5126 for 32-bit numbers, and whether whole numbers stand
    /// for fractions): what is written into them must be rounded as Three.js rounds it there
    std::uint32_t positionType = 5126;
    bool positionNormalized = false;
    /// The same for the normals, and for the picture's places (0: the file has none, and `uv` is all 0)
    std::uint32_t normalType = 5126;
    bool normalNormalized = false;
    std::uint32_t uvType = 5126;
    bool uvNormalized = false;
    /// Carries the web's `_DRIFT` attribute: its vertices are moved as they are drawn (drifting-objects.ts)
    bool drifting = false;
};

struct Mesh {
    std::string name;
    /// JSON, or empty
    std::string extras;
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

/// What a car's surface is, for the light on it: painted or bare parts, or its windows
enum class CarSurface { None, Body, Glass };

/// What a car's material has beyond glTF's (content/car_finish), seen from nearby with Medium graphics and up
struct CarFinish {
    CarSurface surface = CarSurface::None;
    /// Dust and mud stick to it
    bool dirties = false;
    /// How far its lacquer is from flat ("orange peel"); 0 for none
    double peel = 0.0;
    /// Cloth: the colour of its fibres, seen along the surface
    std::optional<std::array<double, 3>> nap;
    /// Metal brushed one way, which draws its highlights out
    bool brushed = false;
    /// Bare carbon: its weave is drawn on it, wherever it has no picture
    bool woven = false;
    /// A door mirror's glass, which shows the horizon behind the car even from above
    bool liftedMirror = false;
    /// How much more of what is around it shows in it
    double reflection = 1.0;
};

/// What a surface is made of, for the scanned detail seen on it from nearby (the web's surface-detail.ts)
enum class SurfaceKind { None, Asphalt, Kerb, Gravel, Grass, Concrete };

/// A circuit's ground whose picture is a photo of the whole site: its emissive texture is a closer one of the
/// same ground, laid over it in the world (the web's ground-detail.ts)
struct GroundDetail {
    /// How wide one copy of it is (m)
    double tile = 1.0;
    /// Its average colour
    std::array<double, 3> mean{1.0, 1.0, 1.0};

    bool operator==(const GroundDetail&) const = default;
};

/// Where a picture lies on the surface (KHR_texture_transform), such as a weave that repeats many times
struct PicturePlace {
    std::array<double, 2> offset{0.0, 0.0};
    std::array<double, 2> scale{1.0, 1.0};
    double rotation = 0.0;

    /// Rows of (across, up, plus) that turn a part's coordinates into the picture's, as Three.js has it
    std::array<std::array<double, 3>, 2> rows() const;
};

/// What rain makes of a circuit's surface, beside the road (the web's trackside-wet.ts)
enum class WetKind {
    /// Nothing: glass, water, lamps
    None,
    /// Sealed and slick
    Paint,
    Asphalt,
    /// Concrete, stone, tyre walls
    Hard,
    Metal,
    /// Grass, soil, gravel: dark, but matte
    Soft,
    /// A name that says nothing, in a converted circuit: soft where it is green, else hard
    ByColour,
    /// Buildings, signs and the like
    Other
};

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
    PicturePlace metallicRoughnessPlace;
    std::optional<std::size_t> normalTexture;
    PicturePlace normalPlace;
    std::optional<std::size_t> occlusionTexture;
    std::optional<std::size_t> emissiveTexture;
    /// How much of `specular` is there (its alpha) and of the clearcoat (its red)
    std::optional<std::size_t> specularTexture;
    PicturePlace specularPlace;
    std::optional<std::size_t> clearcoatTexture;
    PicturePlace clearcoatPlace;
    /// What the converter noted on it, such as a circuit's paint lying over the ground (`depthOffset`): JSON, or empty
    std::string extras;
    /// KHR_materials_unlit (drawn lit here): Three.js makes it a MeshBasicMaterial
    bool unlit = false;
    /// Three.js makes it a MeshPhysicalMaterial (clearcoat, specular and the like)
    bool physical = false;

    // How it is drawn, beyond glTF (a circuit's decals: content/circuit_model)
    /// Pulled towards the eye by this much, as Three.js's polygonOffset with factor and units both this, negated:
    /// paint lying on the ground beneath it
    double depthBias = 0.0;
    /// Whether it hides what is drawn after it and behind (glTF's see-through materials don't)
    bool depthWrite = true;
    /// A circuit's cut-out: its edges cover some of a pixel's samples (the web's `registerCutout`)
    bool coverage = false;
    /// ...with strands about as thin as a texel: a fence, a net, wire
    bool sparse = false;
    /// ...or leaves and the like on cards: lit alike from both sides, matte, and kept whole far away
    /// (`leafShading`)
    bool leaf = false;
    /// A leaf's alpha grows by this much with each halving of its picture, and cards seen nearly edge-on thin
    /// out: read for a circuit's scenery alone (content/scenery)
    double leafAlpha = 0.6;
    bool leafEdges = false;
    /// Its detail from nearby
    SurfaceKind surface = SurfaceKind::None;
    /// The road the cars race on, with the rubber they lay and the marks they leave (asphalt-sheen.ts). It
    /// has its own detail, and `surface` is None.
    bool road = false;
    WetKind wet = WetKind::None;
    std::optional<GroundDetail> groundDetail;
    /// A circuit's cable, built as a tube this thick (its radius, m): far away it is drawn a pixel wide, and
    /// as much fainter (wire-aa.ts). 0 for anything else.
    double cable = 0.0;
    /// A car's
    CarFinish finish;
    /// The metallicRoughnessTexture says how metallic it is, and how rough: false for a channel that is only
    /// a filler
    bool metalnessFromTexture = true;
    bool roughnessFromTexture = true;
    /// Each vertex says how much of the sky it sees past the rest of the car (`_OCCLUSION`, in the last of
    /// its VertexColour)
    bool bakedOcclusion = false;
    /// Drawn after those of a lower order (Three.js's renderOrder), the solid ones and the see-through ones apart
    int drawOrder = 0;

    bool metalnessMapped() const { return metallicRoughnessTexture && metalnessFromTexture; }
    bool roughnessMapped() const { return metallicRoughnessTexture && roughnessFromTexture; }
};

struct Node {
    std::string name;
    /// From this node's space to its parent's
    Matrix local;
    /// Parents come in any order, but there are no circles
    std::optional<std::size_t> parent;
    /// In the file's order
    std::vector<std::size_t> children;
    std::optional<std::size_t> mesh;
    /// What the car's converter noted here, such as where the wheels are: JSON, or empty
    std::string extras;
    /// Not drawn, nor what hangs from it (a circuit's colliders)
    bool hidden = false;
    /// In Model::skins: its mesh follows those bones wherever they are, and not this node
    std::optional<std::size_t> skin;
    /// By its mesh's parts, or empty where none does: which lie on a circuit's ground
    /// (content/visual_road)...
    std::vector<bool> onGround{};
    /// ...and which throw a shadow (content/shadow_casters)
    std::vector<bool> casts{};
    /// In Model::copies: its mesh is there once for each of those (EXT_mesh_gpu_instancing)
    std::optional<std::size_t> copies{};
};

/// Where a mesh stands many times over: from each one's space to its node's, and the colour it is tinted with
struct Copies {
    std::vector<Matrix> places;
    /// As many, or none
    std::vector<std::array<float, 3>> colours;
};

/// Bones that a mesh bends with
struct Skin {
    /// In Model::nodes
    std::vector<std::size_t> joints;
    /// For each, from the mesh's space to the bone's, as they were when the mesh was fitted to them
    std::vector<Matrix> toJoint;
};

/// One thing a clip moves: a node's place, turn or scale, by time
struct AnimationChannel {
    enum class Path { Position, Turn, Scale };
    /// In Model::nodes
    std::size_t node;
    Path path;
    /// Keeps each key's value until the next, rather than blend
    bool steps;
    /// Seconds; at least one
    std::vector<float> times;
    /// `width()` for each time
    std::vector<float> values;

    std::size_t width() const { return path == Path::Turn ? 4 : 3; }
};

struct Animation {
    std::string name;
    std::vector<AnimationChannel> channels;
};

/// One of a file's scenes: its top nodes, in order
struct Scene {
    std::string name;
    /// JSON, or empty
    std::string extras;
    std::vector<std::size_t> nodes;
};

struct Model {
    std::vector<Node> nodes;
    /// All the file's scenes
    std::vector<Scene> scenes;
    /// The shown scene's top nodes, in order (Three.js's `gltf.scene`); every node may still be drawn
    std::vector<std::size_t> roots;
    /// The scene that `roots` come from, if there is one
    std::optional<std::size_t> shownScene;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    std::vector<Texture> textures;
    std::vector<Image> images;
    std::vector<Skin> skins;
    /// Without what we don't move: morph targets, and curves between keys
    std::vector<Animation> animations;
    /// Nodes may share one
    std::vector<Copies> copies{};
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
/// The same with Node::copies, which files that need them are refused without: cars and circuits are drawn
/// once
Model parseCopiedModel(std::span<const std::byte> glb);
Model loadCopiedModel(const std::filesystem::path& file);

} // namespace lcd
