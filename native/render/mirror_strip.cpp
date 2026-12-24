#include "render/mirror_strip.hpp"

#include "render/barrier.hpp"
#include "render/tone_map.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

#include "shaders/mirror_strip.frag.h"
#include "shaders/picture.vert.h"

constexpr VkExtent2D kSize{640, 160};
constexpr float kAspect = 4.0F;
/// From its left to its right (rad)
constexpr float kAcross = 64.0F * std::numbers::pi_v<float> / 180.0F;
/// Over the roll hoop, a little behind the driver, and looking a little down, so that the road fills the
/// lower half
constexpr Vec3 kPlace{0.0F, 1.08F, -0.35F};
constexpr float kDown = 0.035F;
constexpr float kFarthest = 300.0F;

/// As mirror_strip.frag has it
struct Constants {
    float width;
    float height;
    float radius;
    float exposure;
};

constexpr std::array kPoolSizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}};
constexpr std::array kBinding{VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                           VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};

PipelineOptions options(const VkDescriptorSetLayout& layout) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.fragment = mirror_strip_frag;
    out.colourFormat = kGradedFormat;
    out.hasDepth = false;
    out.blend = PipelineOptions::Blend::Over;
    out.pushConstantBytes = sizeof(Constants);
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    out.descriptors = std::span(&layout, 1);
    return out;
}

} // namespace

MirrorStrip::MirrorStrip(const Device& device)
    : behind_(device, kSize), sampler_(device), descriptors_(device, 1, kPoolSizes),
      layout_(descriptors_.layout(kBinding)), set_(descriptors_.allocate(layout_)),
      pipeline_(device, options(layout_)) {
    descriptors_.write(
        set_, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        VkDescriptorImageInfo{sampler_.handle(), behind_.picture().view(), kShaderRead.layout});
}

RearCamera MirrorStrip::camera(const Mat4& car) {
    const auto turned = [&](const Vec3& v) {
        Vec3 out{};
        for (std::size_t i = 0; i < 3; i++)
            out[i] = car[i] * v[0] + car[4 + i] * v[1] + car[8 + i] * v[2];
        return out;
    };
    Vec3 place = turned(kPlace);
    for (std::size_t i = 0; i < 3; i++)
        place[i] += car[12 + i];
    const float cosine = std::cos(kDown);
    const float sine = std::sin(kDown);
    // The nose is along z, so with the car's own axes it looks back
    RearCamera out{{place,
                    {turned({1.0F, 0.0F, 0.0F}), turned({0.0F, cosine, -sine}), turned({0.0F, sine, cosine})},
                    2.0F * std::atan(std::tan(kAcross / 2.0F) / kAspect)},
                   kAspect};
    out.camera.farthest = kFarthest;
    return out;
}

void MirrorStrip::draw(VkCommandBuffer commands, const Place& place, float exposure) const {
    const VkViewport viewport{place.x, place.y, place.width, place.height, 0.0F, 1.0F};
    const float left = std::max(std::floor(place.x), 0.0F);
    const float top = std::max(std::floor(place.y), 0.0F);
    const VkRect2D scissor{{static_cast<std::int32_t>(left), static_cast<std::int32_t>(top)},
                           {static_cast<std::uint32_t>(std::ceil(place.x + place.width) - left),
                            static_cast<std::uint32_t>(std::ceil(place.y + place.height) - top)}};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &scissor);
    pipeline_.bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_.layout(), 0, 1, &set_, 0,
                            nullptr);
    const Constants constants{place.width / place.unit, place.height / place.unit, place.radius, exposure};
    vkCmdPushConstants(commands, pipeline_.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                       &constants);
    vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace lcd
