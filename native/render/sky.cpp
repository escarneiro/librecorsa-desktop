#include "render/sky.hpp"

#include "render/scene_format.hpp"

#include <array>
#include <span>

namespace lcd {

namespace {

#include "shaders/air.frag.h"
#include "shaders/picture.vert.h"
#include "shaders/sky.frag.h"

/// As in sky.frag
struct PlainView {
    /// And in `right` 1 with the sun itself, 0 with only the glow around it
    PictureRays rays;
    SkyLook look;
};
/// As in air.frag
struct AirView {
    PictureRays rays;
    AirLook look;
};

constexpr std::array kSizes{
    VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, Atmosphere::kBindings}};

PipelineOptions options(VkSampleCountFlagBits samples) {
    PipelineOptions out;
    out.vertex = picture_vert;
    out.colourFormat = kSceneFormat;
    out.samples = samples;
    out.depthTest = true;
    out.pushConstantStages = VK_SHADER_STAGE_FRAGMENT_BIT;
    return out;
}

PipelineOptions plainOptions(VkSampleCountFlagBits samples) {
    PipelineOptions out = options(samples);
    out.fragment = sky_frag;
    out.pushConstantBytes = sizeof(PlainView);
    return out;
}

PipelineOptions airOptions(const VkDescriptorSetLayout& tables, VkSampleCountFlagBits samples) {
    PipelineOptions out = options(samples);
    out.fragment = air_frag;
    out.pushConstantBytes = sizeof(AirView);
    out.descriptors = std::span(&tables, 1);
    return out;
}

} // namespace

Sky::Pipelines::Pipelines(const Device& device, VkDescriptorSetLayout tables, VkSampleCountFlagBits samples)
    : plain(device, plainOptions(samples)), air(device, airOptions(tables, samples)) {}

Sky::Sky(const Device& device, const Atmosphere& atmosphere, VkSampleCountFlagBits samples)
    : device_(device), descriptors_(device, 1, kSizes),
      layout_(descriptors_.layout(Atmosphere::bindings(VK_SHADER_STAGE_FRAGMENT_BIT))),
      tables_(descriptors_.allocate(layout_)), single_(device, layout_, VK_SAMPLE_COUNT_1_BIT) {
    atmosphere.write(descriptors_, tables_);
    setSamples(samples);
}

void Sky::setSamples(VkSampleCountFlagBits samples) {
    pipelines_.emplace(device_, layout_, samples);
}

void Sky::show(const SkyMoment& moment, const SkyLook& look, double clock, bool physical, bool clouds) {
    moment_ = moment;
    look_ = look;
    look_.clock = static_cast<float>(clock);
    physical_ = physical;
    clouds_ = clouds;
}

void Sky::draw(VkCommandBuffer commands, const Camera& camera, float aspect) const {
    draw(commands, *pipelines_, camera, aspect, true, clouds_);
}

void Sky::drawReflected(VkCommandBuffer commands, const Camera& camera) const {
    draw(commands, single_, camera, 1.0F, false, false);
}

void Sky::drawBehind(VkCommandBuffer commands, const Camera& camera, float aspect) const {
    draw(commands, single_, camera, aspect, true, false);
}

void Sky::draw(VkCommandBuffer commands, const Pipelines& pipelines, const Camera& camera, float aspect,
               bool sunDisc, bool clouds) const {
    const auto drawWith = [&](const Pipeline& pipeline, const auto& view) {
        pipeline.bind(commands);
        if (physical_)
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.layout(), 0, 1,
                                    &tables_, 0, nullptr);
        vkCmdPushConstants(commands, pipeline.layout(), VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof view, &view);
        vkCmdDraw(commands, 3, 1, 0, 0);
    };
    const PictureRays rays = pictureRays(camera, aspect);
    if (physical_) {
        AirView view{rays, airLook(moment_, camera.position[1], clouds)};
        if (!sunDisc)
            view.look.sunDisc = 0.0F;
        drawWith(pipelines.air, view);
    } else {
        PlainView view{rays, look_};
        view.rays.right[3] = sunDisc ? 1.0F : 0.0F;
        drawWith(pipelines.plain, view);
    }
}

} // namespace lcd
