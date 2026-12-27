#include "render/rear_view.hpp"

#include "render/barrier.hpp"
#include "render/depth.hpp"
#include "render/rendering.hpp"
#include "render/scene_format.hpp"

namespace lcd {

namespace {

// The frame before may still read the picture, and draw its depths
constexpr ImageUse kColourBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                 VK_ACCESS_2_NONE};
constexpr ImageUse kDepthBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
constexpr ImageUse kDepthDrawing{
    VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};

} // namespace

RearView::RearView(const Device& device, VkExtent2D size)
    : colour_(device, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
              VK_IMAGE_ASPECT_COLOR_BIT),
      depth_(device, depth::kFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT) {
    colour_.resize(size);
    depth_.resize(size);
}

void RearView::begin(VkCommandBuffer commands) const {
    transition(commands, colour_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourBefore, kColourTarget);
    transition(commands, depth_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDepthBefore, kDepthDrawing);
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = colour_.view();
    colour.imageLayout = kColourTarget.layout;
    // The sky covers whatever nothing else does
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingAttachmentInfo depthTarget{};
    depthTarget.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthTarget.imageView = depth_.view();
    depthTarget.imageLayout = kDepthDrawing.layout;
    depthTarget.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthTarget.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthTarget.clearValue.depthStencil.depth = depth::kFarthest;
    beginRendering(commands, colour_.extent(), colour, &depthTarget);
}

void RearView::end(VkCommandBuffer commands) const {
    vkCmdEndRendering(commands);
    transition(commands, colour_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

} // namespace lcd
