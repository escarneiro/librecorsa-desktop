#pragma once

#include "render/attachment.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/sampler.hpp"

namespace lcd {

/// The scene as a screen shows it, at the scene's own size (tone_map.hpp to picture.hpp)
constexpr VkFormat kGradedFormat = VK_FORMAT_R8G8B8A8_SRGB;

/// Turns the scene's light into a picture for the screen, of the same size
class ToneMap {
public:
    struct Settings {
        float exposure = 1.0F;
        /// 0 leaves it as it is
        float sharpness = 0.0F;
        /// Smooths its edges, for a scene with one sample for each pixel
        bool smoothed = false;
    };

    explicit ToneMap(const Device& device);

    /// The scene was made again. The card must not be drawing.
    /// @param scene in kShaderRead's layout while it is drawn
    void read(const Attachment& scene);

    /// Covers the whole picture. Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and
    /// scissor set.
    void draw(VkCommandBuffer commands, const Settings& settings) const;

private:
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet scene_;
    Pipeline pipeline_;
};

} // namespace lcd
