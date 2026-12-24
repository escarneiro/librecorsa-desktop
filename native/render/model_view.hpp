#pragma once

#include "content/car_lamps.hpp"
#include "content/car_livery.hpp"
#include "content/model.hpp"
#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/descriptors.hpp"
#include "render/environment.hpp"
#include "render/pipeline.hpp"
#include "render/texture_image.hpp"

#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace lcd {

/// A model on the card, ready to draw
class ModelView {
public:
    /// @param environment what it reflects; has to last as long as this
    /// @param framesInFlight how many frames may be drawing at once
    ModelView(const Device& device, const Environment& environment, const Model& model,
              std::size_t framesInFlight);

    /// Another paint on its materials, or its own again. Waits for the card to finish the frames it draws; unchanged if
    /// this throws.
    /// @param paint read for this model
    void setPaint(const LiveryPaint& paint);

    /// Another picture for one of the model's colour textures from the next frame, of the same size
    /// @param texture in Model::textures
    void setPicture(std::size_t texture, Image picture);
    /// Before drawing a frame: puts the new pictures on the card. Outside vkCmdBeginRendering.
    /// @param frame which of the frames in flight this is; the card has finished its last one
    void renewPictures(VkCommandBuffer commands, std::size_t frame);

    /// Before drawing a frame
    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param nodes from each of the model's nodes to the world, or none to leave them as the model has them
    /// @param hidden of Model::nodes: their own meshes aren't drawn in this frame
    /// @param glowing the parts whose light in this frame isn't their material's own
    void prepare(std::size_t frame, std::span<const Mat4> nodes, std::span<const std::size_t> hidden,
                 std::span<const PartGlow> glowing, const Camera& camera, const Daylight& daylight, float aspect);
    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set
    void drawSolid(VkCommandBuffer commands, std::size_t frame) const;
    /// What can be seen through, once everything solid and the sky are there
    void drawSeeThrough(VkCommandBuffer commands, std::size_t frame) const;

private:
    /// Some triangles with one material, at one place
    struct Part {
        std::uint32_t firstIndex;
        std::uint32_t indexCount;
        std::int32_t firstVertex;
        std::uint32_t material;
        /// In Model::nodes
        std::size_t node;
        /// Of the node's mesh
        std::size_t piece;
        /// In the node's space
        Vec3 centre;
        bool mirrored;
        /// In skins_, if it follows bones
        std::optional<std::size_t> skin;
        /// From a vertex's number to its place in skinned_
        std::int32_t toSkinned;
    };
    struct Look {
        VkDescriptorSet textures;
        bool doubleSided;
        float depthBias;
        bool depthWrite;
    };

    /// As Skin, with its bones' place in the buffer of all
    struct Bones {
        std::uint32_t first;
        std::vector<std::size_t> joints;
        std::vector<Mat4> toJoint;
    };

    void loadGeometry(Upload& upload, const Model& model);
    void loadMaterials(Upload& upload, const Model& model);
    void createDescriptors(const Environment& environment, const Model& model, std::size_t framesInFlight);
    void createPipelines();
    void draw(VkCommandBuffer commands, std::size_t frame, const Pipeline& pipeline,
              const std::vector<Part>& parts, bool writesDepth) const;

    const Device& device_;
    std::optional<Buffer> vertices_;
    std::optional<Buffer> indices_;
    std::optional<Buffer> materials_;
    std::optional<Buffer> skinned_;
    std::vector<std::unique_ptr<Buffer>> bones_;
    std::vector<std::unique_ptr<Buffer>> frameConstants_;
    /// As Model::textures; empty where nothing uses one
    std::vector<std::unique_ptr<TextureImage>> textures_;
    /// The same for textures that hold numbers; a file may use one as both
    std::vector<std::unique_ptr<TextureImage>> dataTextures_;
    /// For materials without a texture: changes nothing
    std::optional<TextureImage> white_;
    /// As Model::materials: the model's own colour texture
    std::vector<const TextureImage*> ownColours_;
    /// To be put on the card, by texture, and for each frame in flight what it reads them from
    std::map<std::size_t, Image> renewed_;
    std::vector<std::vector<std::unique_ptr<Buffer>>> staged_;
    /// The livery's
    std::vector<std::unique_ptr<TextureImage>> paint_;

    VkDescriptorSetLayout frameLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout textureLayout_ = VK_NULL_HANDLE;
    std::optional<Descriptors> descriptors_;
    std::vector<VkDescriptorSet> frameSets_;
    /// As Model::materials, and then one for parts without
    std::vector<Look> looks_;
    std::optional<Pipeline> solid_;
    std::optional<Pipeline> seeThrough_;

    /// Where the model has its nodes, and where the frame being drawn has them
    std::vector<Mat4> rest_;
    std::vector<Mat4> nodes_;
    std::vector<bool> hidden_;
    /// By node and piece
    std::map<std::pair<std::size_t, std::size_t>, PartGlow> glow_;
    std::vector<Bones> skins_;
    std::vector<Mat4> boneMatrices_;
    std::vector<Part> solidParts_;
    std::vector<Part> seeThroughParts_;
    /// As Model::materials: drawOrder
    std::vector<int> orders_;
};

} // namespace lcd
