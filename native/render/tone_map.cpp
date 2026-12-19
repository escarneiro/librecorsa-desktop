#include "render/tone_map.hpp"

#include "render/barrier.hpp"

#include <array>

namespace lcd {

namespace {

#include "shaders/picture.vert.h"
#include "shaders/tone_map.frag.h"

constexpr std::array kSize{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1}};
constexpr std::array kBinding{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1,
                                                           VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

PipelineOptions options(VkFormat colourFormat, const std::array<VkDescriptorSetLayout, 3>& layouts) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.fragment = tone_map_frag;
    out.colourFormat = colourFormat;
    out.hasDepth = false;
    out.pushConstantBytes = sizeof(float);
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    out.descriptors = layouts;
    return out;
}

} // namespace

ToneMap::ToneMap(const Device& device, VkFormat colourFormat, VkDescriptorSetLayout glass,
                 VkDescriptorSetLayout overlay)
    : descriptors_(device, 1, kSize), layout_(descriptors_.layout(kBinding)),
      scene_(descriptors_.allocate(layout_)),
      pipeline_(device, options(colourFormat, {layout_, glass, overlay})) {}

void ToneMap::read(const Attachment& scene) {
    descriptors_.write(scene_, 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                       VkDescriptorImageInfo{VK_NULL_HANDLE, scene.view(), kShaderRead.layout});
}

void ToneMap::draw(VkCommandBuffer commands, float exposure, VkDescriptorSet glass,
                   VkDescriptorSet overlay) const {
    pipeline_.bind(commands);
    const std::array sets{scene_, glass, overlay};
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_.layout(), 0,
                            static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    vkCmdPushConstants(commands, pipeline_.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof exposure,
                       &exposure);
    vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace lcd
