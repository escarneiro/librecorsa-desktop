#pragma once

#include "render/camera.hpp"
#include "render/daylight.hpp"
#include "render/pipeline.hpp"

#include <optional>

namespace lcd {

/// The sky, wherever nothing else is
class Sky {
public:
    Sky(const Device& device, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set: after what is
    /// solid, which it stays behind, and before what can be seen through
    void draw(VkCommandBuffer commands, const Camera& camera, const Daylight& daylight, float aspect) const;
    /// The same in what the car reflects, which has one sample and is as wide as it is tall: without the sun
    /// itself, whose light would make every car look like polished chrome
    void drawReflected(VkCommandBuffer commands, const Camera& camera, const Daylight& daylight) const;
    /// And in a mirror's picture, which has one sample too
    void drawBehind(VkCommandBuffer commands, const Camera& camera, const Daylight& daylight,
                    float aspect) const;

private:
    static void draw(VkCommandBuffer commands, const Pipeline& pipeline, const Camera& camera,
                     const Daylight& daylight, float aspect, float sunDisc);

    const Device& device_;
    std::optional<Pipeline> pipeline_;
    /// For one sample
    Pipeline plain_;
};

} // namespace lcd
