#pragma once

#include "content/headlamps.hpp"
#include "render/camera.hpp"
#include "render/pipeline.hpp"

#include <optional>
#include <span>

namespace lcd {

/// The glare around a car's lamps: a soft round light that faces the camera and goes behind what is before it
class LampFlares {
public:
    LampFlares(const Device& device, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// Over all else. Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set.
    void draw(VkCommandBuffer commands, std::span<const LampFlare> flares, const Camera& camera,
              float aspect) const;

private:
    const Device& device_;
    std::optional<Pipeline> pipeline_;
};

} // namespace lcd
