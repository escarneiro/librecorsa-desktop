#include "render/sun_shadow.hpp"

#include "render/barrier.hpp"
#include "render/depth.hpp"
#include "render/rendering.hpp"

namespace lcd {

namespace {

constexpr VkPipelineStageFlags2 kDepthStages =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
/// The other frame in flight may still read it: wait for that, and forget what is in it
constexpr ImageUse kBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                           VK_ACCESS_2_NONE};
constexpr ImageUse kDrawing{VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};

} // namespace

SunShadow::SunShadow(const Device& device)
    : device_(device), depths_(device, depth::kFormat,
                               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                               VK_IMAGE_ASPECT_DEPTH_BIT) {
    const auto side = static_cast<std::uint32_t>(shape_.mapSize);
    depths_.resize({side * static_cast<std::uint32_t>(kSunCascades), side});
    VkFormatProperties can{};
    vkGetPhysicalDeviceFormatProperties(device_.physical(), depth::kFormat, &can);
    const bool smooth = (can.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    // Between four comparisons, not four depths
    info.magFilter = smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.minFilter = info.magFilter;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.compareEnable = VK_TRUE;
    // Lit where nothing is nearer the sun
    info.compareOp = depth::kNearer;
    check(vkCreateSampler(device_.handle(), &info, nullptr, &sampler_), "vkCreateSampler");
}

SunShadow::~SunShadow() {
    vkDestroySampler(device_.handle(), sampler_, nullptr);
}

VkDescriptorImageInfo SunShadow::descriptor() const {
    return {sampler_, depths_.view(), kShaderRead.layout};
}

void SunShadow::begin(VkCommandBuffer commands) const {
    transition(commands, depths_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kBefore, kDrawing);
    VkRenderingAttachmentInfo target{};
    target.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    target.imageView = depths_.view();
    target.imageLayout = kDrawing.layout;
    target.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    target.clearValue.depthStencil.depth = depth::kFarthest;
    beginRendering(commands, depths_.extent(), target);
}

void SunShadow::aim(VkCommandBuffer commands, const SunCascade& cascade) {
    const auto& [x, y, width, height] = cascade.viewport;
    const VkViewport viewport{x, y, width, height, 0.0F, 1.0F};
    const VkRect2D scissor{{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)},
                           {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &scissor);
}

void SunShadow::end(VkCommandBuffer commands) const {
    vkCmdEndRendering(commands);
    transition(commands, depths_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, kDrawing, kShaderRead);
}

} // namespace lcd
