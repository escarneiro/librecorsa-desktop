#pragma once

#include "content/model.hpp"
#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/pipeline.hpp"
#include "render/texture_image.hpp"

#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// A model on the card, ready to draw
class ModelView {
public:
    /// @param colourFormat of the images it will be drawn to
    /// @param framesInFlight how many frames may be drawing at once
    ModelView(const Device& device, VkFormat colourFormat, const Model& model, std::size_t framesInFlight);
    ~ModelView();
    ModelView(const ModelView&) = delete;
    ModelView& operator=(const ModelView&) = delete;

    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set
    /// @param frame which of the frames in flight this is; the card has finished its last one
    void draw(VkCommandBuffer commands, std::size_t frame, const OrbitCamera& camera, VkExtent2D size);

private:
    /// Some triangles with one material, at one place
    struct Part {
        std::uint32_t firstIndex;
        std::uint32_t indexCount;
        std::int32_t firstVertex;
        std::uint32_t material;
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
    void createDescriptors(const Model& model, std::size_t framesInFlight);
    void createPipelines(VkFormat colourFormat);
    void drawPart(VkCommandBuffer commands, const Pipeline& pipeline, const Part& part) const;

    const Device& device_;
    std::optional<Buffer> vertices_;
    std::optional<Buffer> indices_;
    std::optional<Buffer> materials_;
    std::vector<std::unique_ptr<Buffer>> frameConstants_;
    /// As Model::textures; empty where nothing uses one
    std::vector<std::unique_ptr<TextureImage>> textures_;
    /// For materials without a texture
    std::optional<TextureImage> white_;

    VkDescriptorSetLayout frameLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout textureLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> frameSets_;
    /// As Model::materials, and then one for parts without
    std::vector<Look> looks_;
    std::optional<Pipeline> solid_;
    std::optional<Pipeline> seeThrough_;

    std::vector<Part> solidParts_;
    std::vector<Part> seeThroughParts_;
};

} // namespace lcd
