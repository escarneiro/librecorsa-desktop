#pragma once

#include "render/vulkan.hpp"

namespace lcd {

/// Starts drawing to all of these images, which have this size, and sets the viewport and scissor to all of
/// it
/// @param depth may be null
void beginRendering(VkCommandBuffer commands, VkExtent2D size, const VkRenderingAttachmentInfo& colour,
                    const VkRenderingAttachmentInfo* depth);
/// The same to an image of depths alone
void beginRendering(VkCommandBuffer commands, VkExtent2D size, const VkRenderingAttachmentInfo& depth);

} // namespace lcd
