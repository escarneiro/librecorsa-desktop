#pragma once

#include "content/model.hpp"
#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/descriptors.hpp"
#include "render/environment.hpp"
#include "render/pipeline.hpp"
#include "render/texture_image.hpp"

#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// A model on the card, ready to draw
class ModelView {
public:
    /// @param environment what it reflects; has to last as long as this
    /// @param framesInFlight how many frames may be drawing at once
    ModelView(const Device& device, const Environment& environment, const Model& model,
              std::size_t framesInFlight);

    /// Before drawing a frame
    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param place where the model is in the world
    void prepare(std::size_t frame, const Mat4& place, const OrbitCamera& camera, const Daylight& daylight,
                 float aspect);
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
        /// In the model
        Mat4 world;
        Vec3 centre;
        bool mirrored;
    };
    struct Look {
        VkDescriptorSet textures;
        bool doubleSided;
    };

    void loadGeometry(Upload& upload, const Model& model);
    void loadMaterials(Upload& upload, const Model& model);
    void createDescriptors(const Environment& environment, const Model& model, std::size_t framesInFlight);
    void createPipelines();
    void draw(VkCommandBuffer commands, std::size_t frame, const Pipeline& pipeline,
              const std::vector<Part>& parts) const;

    const Device& device_;
    std::optional<Buffer> vertices_;
    std::optional<Buffer> indices_;
    std::optional<Buffer> materials_;
    std::vector<std::unique_ptr<Buffer>> frameConstants_;
    /// As Model::textures; empty where nothing uses one
    std::vector<std::unique_ptr<TextureImage>> textures_;
    /// The same for textures that hold numbers; a file may use one as both
    std::vector<std::unique_ptr<TextureImage>> dataTextures_;
    /// For materials without a texture: changes nothing
    std::optional<TextureImage> white_;

    VkDescriptorSetLayout frameLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout textureLayout_ = VK_NULL_HANDLE;
    std::optional<Descriptors> descriptors_;
    std::vector<VkDescriptorSet> frameSets_;
    /// As Model::materials, and then one for parts without
    std::vector<Look> looks_;
    std::optional<Pipeline> solid_;
    std::optional<Pipeline> seeThrough_;

    /// Where the frame being drawn has the model
    Mat4 place_{};
    std::vector<Part> solidParts_;
    std::vector<Part> seeThroughParts_;
};

} // namespace lcd
