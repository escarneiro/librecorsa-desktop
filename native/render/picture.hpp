#pragma once

#include "render/attachment.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/sampler.hpp"

namespace lcd {

/// Shows the scene's picture (tone_map.hpp) in the window, whatever the size of each, blurred behind panes of
/// glass and with the interface over it
class Picture {
public:
    /// @param colourFormat of the window
    /// @param glass the layout of set 1: Glass::pictureLayout()
    /// @param overlay the layout of set 2: Overlay::layout()
    Picture(const Device& device, VkFormat colourFormat, VkDescriptorSetLayout glass,
            VkDescriptorSetLayout overlay);

    /// The scene's picture was made again. The card must not be drawing.
    /// @param graded in kShaderRead's layout while it is drawn
    void read(const Attachment& graded);

    /// Covers the whole window. Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and
    /// scissor set.
    /// @param edgeAdaptive to enlarge a smaller picture along its edges, sharpened by this much
    /// @param glass Glass::pictureSet() of this frame
    /// @param overlay Overlay::set(), in kShaderRead's layout and of the window's size
    void draw(VkCommandBuffer commands, bool edgeAdaptive, float sharpness, VkDescriptorSet glass,
              VkDescriptorSet overlay) const;

private:
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet graded_;
    Pipeline pipeline_;
};

} // namespace lcd
