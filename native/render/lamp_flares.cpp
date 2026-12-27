#include "render/lamp_flares.hpp"

#include "render/scene_format.hpp"

#include <array>

namespace lcd {

namespace {

#include "shaders/lamp_flare.frag.h"
#include "shaders/lamp_flare.vert.h"

struct Constants {
    /// In the picture (before the division): its middle, and half of it to the right and up
    std::array<float, 4> middle;
    std::array<float, 4> right;
    std::array<float, 4> up;
    std::array<float, 4> light;
};

} // namespace

LampFlares::LampFlares(const Device& device, VkSampleCountFlagBits samples) : device_(device) {
    setSamples(samples);
}

void LampFlares::setSamples(VkSampleCountFlagBits samples) {
    PipelineOptions options;
    options.vertex = lamp_flare_vert;
    options.fragment = lamp_flare_frag;
    options.colourFormat = kSceneFormat;
    options.samples = samples;
    options.strip = true;
    options.depthTest = true;
    options.blend = PipelineOptions::Blend::Add;
    options.pushConstantBytes = sizeof(Constants);
    options.pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pipeline_.emplace(device_, options);
}

void LampFlares::draw(VkCommandBuffer commands, std::span<const LampFlare> flares, const Camera& camera,
                      float aspect) const {
    if (flares.empty())
        return;
    pipeline_->bind(commands);
    const Mat4 toPicture = camera.viewProjection(aspect);
    const auto shown = [&](const Vec3& v, float w) {
        std::array<float, 4> out{};
        for (std::size_t row = 0; row < 4; row++)
            out[row] = toPicture[row] * v[0] + toPicture[4 + row] * v[1] + toPicture[8 + row] * v[2] +
                       toPicture[12 + row] * w;
        return out;
    };
    for (const LampFlare& flare : flares) {
        const auto half = [&](const Vec3& axis) {
            const float size = static_cast<float>(flare.size) / 2.0F;
            return shown({axis[0] * size, axis[1] * size, axis[2] * size}, 0.0F);
        };
        const Constants constants{
            shown({static_cast<float>(flare.position.x), static_cast<float>(flare.position.y),
                   static_cast<float>(flare.position.z)},
                  1.0F),
            half(camera.axes.right),
            half(camera.axes.up),
            {static_cast<float>(flare.light[0]), static_cast<float>(flare.light[1]),
             static_cast<float>(flare.light[2]), 0.0F}};
        vkCmdPushConstants(commands, pipeline_->layout(),
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants,
                           &constants);
        vkCmdDraw(commands, 4, 1, 0, 0);
    }
}

} // namespace lcd
