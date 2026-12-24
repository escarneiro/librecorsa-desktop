#pragma once

#include "render/camera.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/texture_image.hpp"

#include <optional>

namespace lcd {

/// Where a car or a tyre darkens the road under itself
struct Footprint {
    /// From its axes (x to the left, y up, z forward) to the world, on the road under its middle
    Mat4 place;
    /// Across and along (m)
    std::array<float, 2> size;
    /// Against the darkest there is
    float darkness = 1.0F;
};

/// The rounded rectangle, blurred well into its margin, that the web version paints for it: 128 by 128, all
/// black
Image contactShade();
/// A tyre's: round, darkest in the middle
Image tyreShade();

/// The soft dark patch right under a car, which the sun's shadow maps are too coarse for (the web version's
/// src/lib/render/contact-shadow.ts), and one under each tyre (tyre-contact-shadow.ts)
class ContactShadow {
public:
    enum class Of { Car, Tyre };

    ContactShadow(const Device& device, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// Over what is solid and under what can be seen through. Between vkCmdBeginRendering and
    /// vkCmdEndRendering, with the viewport and scissor set.
    void draw(VkCommandBuffer commands, Of of, const Footprint& footprint, const Camera& camera,
              float aspect) const;

private:
    const Device& device_;
    /// By Of
    std::array<std::optional<TextureImage>, 2> shades_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    std::array<VkDescriptorSet, 2> sets_;
    std::optional<Pipeline> pipeline_;
};

} // namespace lcd
