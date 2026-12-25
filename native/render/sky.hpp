#pragma once

#include "render/air_look.hpp"
#include "render/atmosphere.hpp"
#include "render/camera.hpp"
#include "render/pipeline.hpp"

#include <optional>

namespace lcd {

/// The sky, wherever nothing else is: the plain one (sky.frag), or the one that the air's light makes
/// (air.frag)
class Sky {
public:
    Sky(const Device& device, const Atmosphere& atmosphere, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// What it shows from now on
    /// @param look the plain one's
    /// @param clock of the plain one's clouds (s)
    /// @param clouds are drawn over the other in the player's view; reflections and mirrors have a grey sky
    /// instead
    void show(const SkyMoment& moment, const SkyLook& look, double clock, bool physical, bool clouds);

    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set: after what is
    /// solid, which it stays behind, and before what can be seen through
    void draw(VkCommandBuffer commands, const Camera& camera, float aspect) const;
    /// The same in what the car reflects, which has one sample and is as wide as it is tall: without the sun
    /// itself, whose light would make every car look like polished chrome
    void drawReflected(VkCommandBuffer commands, const Camera& camera) const;
    /// And in a mirror's picture, which has one sample too
    void drawBehind(VkCommandBuffer commands, const Camera& camera, float aspect) const;

private:
    struct Pipelines {
        Pipelines(const Device& device, VkDescriptorSetLayout tables, VkSampleCountFlagBits samples);
        Pipeline plain;
        Pipeline air;
    };
    void draw(VkCommandBuffer commands, const Pipelines& pipelines, const Camera& camera, float aspect,
              bool sunDisc, bool clouds) const;

    const Device& device_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet tables_;
    std::optional<Pipelines> pipelines_;
    /// For one sample
    Pipelines single_;
    SkyMoment moment_;
    SkyLook look_{};
    bool physical_ = false;
    bool clouds_ = false;
};

} // namespace lcd
