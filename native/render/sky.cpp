#include "render/sky.hpp"

#include "render/scene_format.hpp"

#include <cmath>

namespace lcd {

namespace {

#include "shaders/picture.vert.h"
#include "shaders/sky.frag.h"

/// As in sky.frag
struct View {
    /// And 1 with the sun itself, 0 with only the glow around it
    std::array<float, 4> right;
    std::array<float, 4> up;
    std::array<float, 4> back;
    Daylight daylight;
};

std::array<float, 4> scaled(const Vec3& v, float by) {
    return {v[0] * by, v[1] * by, v[2] * by, 0.0F};
}

PipelineOptions options(VkSampleCountFlagBits samples) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.fragment = sky_frag;
    out.colourFormat = kSceneFormat;
    out.samples = samples;
    out.depthTest = true;
    out.pushConstantBytes = sizeof(View);
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    return out;
}

} // namespace

Sky::Sky(const Device& device, VkSampleCountFlagBits samples)
    : device_(device), plain_(device, options(VK_SAMPLE_COUNT_1_BIT)) {
    setSamples(samples);
}

void Sky::setSamples(VkSampleCountFlagBits samples) {
    pipeline_.emplace(device_, options(samples));
}

void Sky::draw(VkCommandBuffer commands, const Camera& camera, const Daylight& daylight, float aspect) const {
    draw(commands, *pipeline_, camera, daylight, aspect, 1.0F);
}

void Sky::drawReflected(VkCommandBuffer commands, const Camera& camera, const Daylight& daylight) const {
    draw(commands, plain_, camera, daylight, 1.0F, 0.0F);
}

void Sky::drawBehind(VkCommandBuffer commands, const Camera& camera, const Daylight& daylight,
                     float aspect) const {
    draw(commands, plain_, camera, daylight, aspect, 1.0F);
}

void Sky::draw(VkCommandBuffer commands, const Pipeline& pipeline, const Camera& camera,
               const Daylight& daylight, float aspect, float sunDisc) {
    const Camera::Axes& axes = camera.axes;
    const float edge = std::tan(camera.fieldOfView / 2.0F);
    // The lens shift moves the picture across: a point's ray is the one 2 × shiftX to its left, and so
    // upwards
    const float shift = 2.0F * camera.shiftX * edge * aspect;
    const float lift = 2.0F * camera.shiftY * edge;
    Vec3 back{};
    for (std::size_t i = 0; i < 3; i++)
        back[i] = axes.back[i] + shift * axes.right[i] + lift * axes.up[i];
    View view{scaled(axes.right, edge * aspect), scaled(axes.up, edge), scaled(back, 1.0F), daylight};
    view.right[3] = sunDisc;
    pipeline.bind(commands);
    vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof view, &view);
    vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace lcd
