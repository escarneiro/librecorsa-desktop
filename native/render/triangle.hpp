#pragma once

#include "render/pipeline.hpp"

namespace lcd {

/// The first thing drawn, until there is a scene
class Triangle {
public:
    /// @param colourFormat of the images it will be drawn to
    Triangle(const Device& device, VkFormat colourFormat);

    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set
    /// @param angle of the near triangle, in radians
    /// @param size of the picture
    void draw(VkCommandBuffer commands, float angle, VkExtent2D size) const;

private:
    Pipeline pipeline_;
};

} // namespace lcd
