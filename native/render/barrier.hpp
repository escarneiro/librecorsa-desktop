#pragma once

#include "render/vulkan.hpp"

namespace lcd {

/// What an image is used for, as a barrier wants to know it
struct ImageUse {
    VkImageLayout layout;
    VkPipelineStageFlags2 stage;
    VkAccessFlags2 access;
};

/// Being drawn to
constexpr ImageUse kColourTarget{
    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
/// Being read by fragment shaders
constexpr ImageUse kShaderRead{VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};

/// Ends one use of some of an image's levels and starts another, which waits for the first
void transition(VkCommandBuffer commands, VkImage image, const VkImageSubresourceRange& range,
                const ImageUse& from, const ImageUse& to);
/// The same for an image with a single level
void transition(VkCommandBuffer commands, VkImage image, VkImageAspectFlags aspect, const ImageUse& from,
                const ImageUse& to);

} // namespace lcd
