#pragma once

#include "content/car_levels.hpp"
#include "content/car_livery.hpp"
#include "content/model.hpp"
#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/descriptors.hpp"
#include "render/texture_image.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

class SurfaceMaps;
class Upload;

/// Where Vertex is in a pipeline
inline constexpr std::array<VkVertexInputAttributeDescription, 3> kModelVertices{{
    {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
    {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
    {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
}};
/// Without the direction it faces, for shadows
inline constexpr std::array<VkVertexInputAttributeDescription, 2> kShadowVertices{kModelVertices[0],
                                                                                  kModelVertices[2]};

/// What of a model is on the card: its triangles, materials and pictures. One is enough for all that show the
/// model, however many and wherever they are.
class ModelParts {
public:
    /// @param surfaces has to last as long as this
    /// @param levels the plainer ones that Part::levels then has; none for a model that is always drawn whole
    ModelParts(const Device& device, const SurfaceMaps& surfaces, const Model& model,
               const CarLevels* levels = nullptr);

    /// CarLevels: whole, in the middle distance, and far away
    static constexpr std::size_t kLevels = 3;
    /// Its vertices are white (model.glsl's NO_COLOURS)
    static constexpr std::int32_t kNoColours = std::numeric_limits<std::int32_t>::min();
    /// Some triangles with one material, at one place
    struct Part {
        struct Triangles {
            std::uint32_t firstIndex = 0;
            std::uint32_t indexCount = 0;
        };
        std::array<Triangles, kLevels> levels;
        /// In parts()
        std::uint32_t index;
        std::int32_t firstVertex;
        std::uint32_t material;
        /// In Model::nodes
        std::size_t node;
        /// Of the node's mesh
        std::size_t piece;
        /// In the node's space: the middle of the box around it, and how far its corners are from there
        Vec3 centre;
        float reach;
        bool mirrored;
        /// In skins(), if it follows bones
        std::optional<std::size_t> skin;
        /// From a vertex's number to its place in skinned()
        std::int32_t toSkinned;
        /// To its place in colours(), or kNoColours
        std::int32_t toColours = kNoColours;
        bool casts;
    };
    struct Look {
        VkDescriptorSet textures;
        bool doubleSided;
        float depthBias;
        bool depthWrite;
        /// Has holes
        bool cut;
        /// Its edges cover some of a pixel's samples, where there are several
        bool coverage;
        /// A fence, a net and the like: with one sample, far away it is a veil
        bool sparse;
        bool seeThrough;
        /// Material::drawOrder
        int order;
    };
    /// As Skin, with its bones' place among those of all
    struct Bones {
        std::uint32_t first;
        std::vector<std::size_t> joints;
        std::vector<Mat4> toJoint;
    };

    /// Binds the triangles
    void bind(VkCommandBuffer commands) const;
    const Buffer& materials() const { return *materials_; }
    const Buffer& skinned() const { return *skinned_; }
    /// MeshPart::colours of all that have any
    const Buffer& colours() const { return *colours_; }
    /// Whether any has: only then its shaders have to read them
    bool coloured() const { return coloured_; }
    /// Of set 1 of the shaders: a material's pictures
    VkDescriptorSetLayout textureLayout() const { return textureLayout_; }
    /// As Model::materials, and then one for parts without
    const std::vector<Look>& looks() const { return looks_; }
    /// Those that are drawn, by node
    const std::vector<Part>& parts() const { return parts_; }
    /// Those that throw shadows: first those without holes
    const std::vector<Part>& castingParts() const { return castingParts_; }
    const std::vector<Bones>& skins() const { return skins_; }
    /// Of all skins, at least 1
    std::size_t boneCount() const { return boneCount_; }
    /// Where the model has its nodes
    const std::vector<Mat4>& rest() const { return rest_; }
    /// Whether any material has a car's finishes
    bool finishes() const { return finishes_; }

    /// Another picture for one of the model's colour textures from the next frame, of the same size
    /// @param texture in Model::textures
    void setPicture(std::size_t texture, Image picture);
    /// Before drawing a frame: puts the new pictures on the card. Outside vkCmdBeginRendering.
    /// @param frame which of the frames in flight this is; the card has finished its last one
    void renewPictures(VkCommandBuffer commands, std::size_t frame);

    /// One of its liveries on the card: other colour textures for some materials, and another finish
    class Paint {
    public:
        /// @param of has to last as long as this
        /// @param paint read for this model
        Paint(const Device& device, const ModelParts& of, const LiveryPaint& paint);
        /// What the material is drawn with
        VkDescriptorSet textures(std::size_t material) const { return sets_[material]; }

    private:
        std::vector<std::unique_ptr<TextureImage>> images_;
        /// Of those with a finish of their own
        std::vector<std::unique_ptr<Buffer>> coats_;
        std::optional<Descriptors> descriptors_;
        /// As ModelParts::looks()
        std::vector<VkDescriptorSet> sets_;
    };

private:
    void loadGeometry(Upload& upload, const Model& model, const CarLevels* levels);
    void loadMaterials(Upload& upload, const Model& model);
    void createLooks(const Model& model);
    /// In place of a material's own pictures
    struct Repaint {
        /// None to keep it
        const TextureImage* colour = nullptr;
        /// How rough, how metallic and how lacquered it is
        const TextureImage* finish = nullptr;
        /// Its Coat, if it isn't the material's own
        const Buffer* coat = nullptr;
    };
    void writeTextures(const Descriptors& descriptors, VkDescriptorSet set, std::size_t material,
                       const Repaint& repaint) const;

    const Device& device_;
    const SurfaceMaps& surfaces_;
    std::optional<Buffer> vertices_;
    std::optional<Buffer> indices_;
    std::optional<Buffer> materials_;
    std::optional<Buffer> skinned_;
    std::optional<Buffer> colours_;
    bool coloured_ = false;
    /// As Model::textures; empty where nothing uses one
    std::vector<std::unique_ptr<TextureImage>> textures_;
    /// The same for textures that hold numbers; a file may use one as both
    std::vector<std::unique_ptr<TextureImage>> dataTextures_;
    /// For materials without a texture: changes nothing
    std::optional<TextureImage> white_;
    /// The Coat that says a material keeps its own
    std::optional<Buffer> bare_;
    /// To be put on the card, by texture, and for each frame in flight what it reads them from
    std::map<std::size_t, Image> renewed_;
    std::map<std::size_t, std::vector<std::unique_ptr<Buffer>>> staged_;
    std::optional<Descriptors> descriptors_;
    VkDescriptorSetLayout textureLayout_ = VK_NULL_HANDLE;
    std::vector<Look> looks_;
    /// As looks_: the textures of each, by binding, and its surface's detail
    struct Pictures {
        std::array<const TextureImage*, 7> textures;
        SurfaceKind detail;
    };
    std::vector<Pictures> pictures_;
    bool finishes_ = false;
    std::vector<Mat4> rest_;
    std::vector<Bones> skins_;
    std::size_t boneCount_ = 1;
    std::vector<Part> parts_;
    std::vector<Part> castingParts_;
};

} // namespace lcd
