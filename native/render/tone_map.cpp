#include "render/tone_map.hpp"

#include "render/barrier.hpp"
#include "render/camera.hpp"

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
    std::int32_t glowing;
    float nearest;
    float speedBlur;
    float darkening;
    std::int32_t looks;
    ColourLook look;
};

constexpr std::uint32_t kPictures = 4;
constexpr std::array kSize{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kPictures}};
constexpr auto kBinding = [] {
    std::array<VkDescriptorSetLayoutBinding, kPictures> out{};
    for (std::uint32_t i = 0; i < kPictures; i++)
        out[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    return out;
}();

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
      pictures_(descriptors_.allocate(layout_)), pipeline_(device, options(layout_)) {}

void ToneMap::read(const Pictures& from) {
    for (std::uint32_t binding = 0;
         const VkImageView view : {from.scene, from.glow, from.creases, from.depths})
        // Something has to be there, even if it is never read
        descriptors_.write(pictures_, binding++, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                           VkDescriptorImageInfo{sampler_.handle(),
                                                 view != VK_NULL_HANDLE ? view : from.scene,
                                                 kShaderRead.layout});
}

void ToneMap::draw(VkCommandBuffer commands, const Settings& settings) const {
    pipeline_.bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_.layout(), 0, 1, &pictures_,
                            0, nullptr);
    const Constants constants{settings.exposure,
                              settings.sharpness,
                              settings.smoothed ? 1 : 0,
                              settings.glowing ? 1 : 0,
                              settings.creases ? Camera::kNearest : 0.0F,
                              settings.speedBlur,
                              settings.darkening,
                              settings.look == ColourLook{} ? 0 : 1,
                              settings.look};
    vkCmdPushConstants(commands, pipeline_.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                       &constants);
    vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace lcd
