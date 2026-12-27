#pragma once

#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/rear_view.hpp"
#include "render/sampler.hpp"

namespace lcd {

/// The HUD's mirror (hud/hud_mirror): a strip at the top of the screen that shows the road behind the car
class MirrorStrip {
public:
    explicit MirrorStrip(const Device& device);

    /// What it shows
    const RearView& behind() const { return behind_; }
    /// The camera of that: over the car's roof
    /// @param car its axes, from its origin on the ground, to the world
    static RearCamera camera(const Mat4& car);

    struct Place {
        // In the picture's pixels
        float x = 0.0F;
        float y = 0.0F;
        float width = 0.0F;
        float height = 0.0F;
        /// How many of them for each of the interface's units
        float unit = 1.0F;
        /// Of the corners, in the interface's units
        float radius = 0.0F;
    };
    /// Over the scene's picture that is fit for a screen (kGradedFormat), between vkCmdBeginRendering and
    /// vkCmdEndRendering. Changes the viewport and the scissor.
    /// @param exposure the scene's
    void draw(VkCommandBuffer commands, const Place& place, float exposure) const;

private:
    RearView behind_;
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet set_;
    Pipeline pipeline_;
};

} // namespace lcd
