#include "render/tone_map.hpp"

#include "render/barrier.hpp"

#include <array>

namespace lcd {

namespace {

#include "shaders/picture.vert.h"
#include "shaders/tone_map.frag.h"

/// As tone_map.frag has it
struct Constants {
    float exposure;
    float sharpness;
    std::int32_t smoothing;
};

constexpr std::array kSize{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}};
constexpr std::array kBinding{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                           VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

PipelineOptions options(const VkDescriptorSetLayout& layout) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.fragment = tone_map_frag;
    out.colourFormat = kGradedFormat;
    out.hasDepth = false;
    out.pushConstantBytes = sizeof(Constants);
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    out.descriptors = std::span(&layout, 1);
    return out;
}

} // namespace

ToneMap::ToneMap(const Device& device)
    : sampler_(device), descriptors_(device, 1, kSize), layout_(descriptors_.layout(kBinding)),
      scene_(descriptors_.allocate(layout_)), pipeline_(device, options(layout_)) {}

void ToneMap::read(const Attachment& scene) {
    descriptors_.write(scene_, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                       VkDescriptorImageInfo{sampler_.handle(), scene.view(), kShaderRead.layout});
}

void ToneMap::draw(VkCommandBuffer commands, const Settings& settings) const {
    pipeline_.bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_.layout(), 0, 1, &scene_, 0,
                            nullptr);
    const Constants constants{settings.exposure, settings.sharpness, settings.smoothed ? 1 : 0};
    vkCmdPushConstants(commands, pipeline_.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                       &constants);
    vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace lcd
