#pragma once

#include "render/attachment.hpp"
#include "render/camera.hpp"

namespace lcd {

/// Looking backwards from a car
struct RearCamera {
    Camera camera;
    /// The picture's width over its height
    float aspect = 1.0F;
};

/// A picture of the scene behind a car, for a mirror: light of any brightness, with one sample for each pixel
class RearView {
public:
    RearView(const Device& device, VkExtent2D size);

    /// Around the drawing of all of it: vkCmdBeginRendering, vkCmdEndRendering and what belongs to them.
    /// Fragment shaders can read it afterwards.
    void begin(VkCommandBuffer commands) const;
    void end(VkCommandBuffer commands) const;

    /// In kShaderRead's layout once it has been drawn
    const Attachment& picture() const { return colour_; }

private:
    Attachment colour_;
    Attachment depth_;
};

} // namespace lcd
