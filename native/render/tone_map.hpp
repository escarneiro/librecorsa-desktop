#pragma once

#include "render/attachment.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"

namespace lcd {

/// Turns the scene's light into a picture for the screen
class ToneMap {
public:
    /// @param colourFormat of the picture
    ToneMap(const Device& device, VkFormat colourFormat);

    /// The scene was made again. The card must not be drawing.
    /// @param scene of the picture's size, in kShaderRead's layout while it is drawn
    void read(const Attachment& scene);

    /// Covers the whole picture. Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and
    /// scissor set.
    void draw(VkCommandBuffer commands, float exposure) const;

private:
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet scene_;
    Pipeline pipeline_;
};

} // namespace lcd
