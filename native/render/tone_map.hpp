#pragma once

#include "render/attachment.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"

namespace lcd {

/// Turns the scene's light into a picture for the screen, with the scene blurred behind panes of glass
class ToneMap {
public:
    /// @param colourFormat of the picture
    /// @param glass the layout of set 1: Glass::pictureLayout()
    /// @param overlay the layout of set 2: Overlay::layout()
    ToneMap(const Device& device, VkFormat colourFormat, VkDescriptorSetLayout glass,
            VkDescriptorSetLayout overlay);

    /// The scene was made again. The card must not be drawing.
    /// @param scene of the picture's size, in kShaderRead's layout while it is drawn
    void read(const Attachment& scene);

    /// Covers the whole picture. Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and
    /// scissor set.
    /// @param glass Glass::pictureSet() of this frame
    /// @param overlay Overlay::set(), in kShaderRead's layout
    void draw(VkCommandBuffer commands, float exposure, VkDescriptorSet glass, VkDescriptorSet overlay) const;

private:
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet scene_;
    Pipeline pipeline_;
};

} // namespace lcd
