#include "render/picture.hpp"

#include "render/barrier.hpp"

#include <array>

namespace lcd {

namespace {

#include "shaders/picture.frag.h"
#include "shaders/picture.vert.h"

/// As picture.frag has it
struct Constants {
    std::int32_t edgeAdaptive;
    float sharpness;
};

constexpr std::array kSize{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}};
constexpr std::array kBinding{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                           VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

PipelineOptions options(VkFormat colourFormat, const std::array<VkDescriptorSetLayout, 3>& layouts) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.fragment = picture_frag;
    out.colourFormat = colourFormat;
    out.hasDepth = false;
    out.pushConstantBytes = sizeof(Constants);
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    out.descriptors = layouts;
    return out;
}

} // namespace

Picture::Picture(const Device& device, VkFormat colourFormat, VkDescriptorSetLayout glass,
                 VkDescriptorSetLayout overlay)
    : sampler_(device), descriptors_(device, 1, kSize), layout_(descriptors_.layout(kBinding)),
      graded_(descriptors_.allocate(layout_)),
      pipeline_(device, options(colourFormat, {layout_, glass, overlay})) {}

void Picture::read(const Attachment& graded) {
    descriptors_.write(graded_, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                       VkDescriptorImageInfo{sampler_.handle(), graded.view(), kShaderRead.layout});
}

void Picture::draw(VkCommandBuffer commands, bool edgeAdaptive, float sharpness, VkDescriptorSet glass,
                   VkDescriptorSet overlay) const {
    pipeline_.bind(commands);
    const std::array sets{graded_, glass, overlay};
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_.layout(), 0,
                            static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    const Constants constants{edgeAdaptive ? 1 : 0, sharpness};
    vkCmdPushConstants(commands, pipeline_.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                       &constants);
    vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace lcd
