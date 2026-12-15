#pragma once

#include "render/device.hpp"

namespace lcd {

/// The first thing drawn, until there is a scene
class Triangle {
public:
    /// @param colourFormat of the images it will be drawn to
    Triangle(const Device& device, VkFormat colourFormat);
    ~Triangle();
    Triangle(const Triangle&) = delete;
    Triangle& operator=(const Triangle&) = delete;

    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set
    void draw(VkCommandBuffer commands) const;

private:
    const Device& device_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace lcd
