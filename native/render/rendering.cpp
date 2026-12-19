#include "render/rendering.hpp"

namespace lcd {

void beginRendering(VkCommandBuffer commands, VkExtent2D size, const VkRenderingAttachmentInfo& colour,
                    const VkRenderingAttachmentInfo* depth) {
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea.extent = size;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &colour;
    rendering.pDepthAttachment = depth;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{0.0F, 0.0F, static_cast<float>(size.width), static_cast<float>(size.height),
                              0.0F, 1.0F};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, size};
    vkCmdSetScissor(commands, 0, 1, &scissor);
}

} // namespace lcd
