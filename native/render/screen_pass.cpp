#include "render/screen_pass.hpp"

#include "render/barrier.hpp"
#include "render/rendering.hpp"

namespace lcd {

namespace {

#include "shaders/picture.vert.h"

} // namespace

PipelineOptions screenPassOptions(std::span<const std::uint32_t> fragment, VkFormat format,
                                  std::uint32_t constants, const VkDescriptorSetLayout& layout) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.fragment = fragment;
    out.colourFormat = format;
    out.hasDepth = false;
    out.pushConstantBytes = constants;
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    out.descriptors = std::span(&layout, 1);
    return out;
}

void screenPass(VkCommandBuffer commands, const Attachment& target, const Pipeline& pipeline,
                VkDescriptorSet set, std::span<const std::byte> constants) {
    // The other frame in flight may still read it
    constexpr ImageUse before{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                              VK_ACCESS_2_NONE};
    transition(commands, target.image(), VK_IMAGE_ASPECT_COLOR_BIT, before, kColourTarget);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = target.view();
    colour.imageLayout = kColourTarget.layout;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    beginRendering(commands, target.extent(), colour, nullptr);
    pipeline.bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1, &set, 0,
                            nullptr);
    if (!constants.empty())
        vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           static_cast<std::uint32_t>(constants.size()), constants.data());
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);
    transition(commands, target.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

} // namespace lcd
