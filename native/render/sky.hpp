#pragma once

#include "render/camera.hpp"
#include "render/daylight.hpp"
#include "render/pipeline.hpp"

namespace lcd {

/// The sky, wherever nothing else is
class Sky {
public:
    explicit Sky(const Device& device);

    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set: after what is
    /// solid, which it stays behind, and before what can be seen through
    void draw(VkCommandBuffer commands, const OrbitCamera& camera, const Daylight& daylight,
              float aspect) const;

private:
    Pipeline pipeline_;
};

} // namespace lcd
