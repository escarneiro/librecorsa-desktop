#pragma once

#include "render/attachment.hpp"
#include "render/camera.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/sampler.hpp"

namespace lcd {

/// How much of the sky's light corners and creases lose, from what the depths of the picture show around each
/// pixel, at half the scene's size (the web's screen-ao.ts). tone_map.frag darkens the scene by it.
class Occlusion {
public:
    explicit Occlusion(const Device& device);

    /// The scene was made again. The card must not be drawing.
    /// @param depths of the scene, with one sample for each pixel, in kShaderRead's layout while it is drawn
    void read(const Attachment& depths);
    /// @param samples how many places around each pixel are looked at
    void draw(VkCommandBuffer commands, const Camera& camera, int samples) const;
    /// The share of the light left, and how far into the picture it is (m); in kShaderRead's layout once
    /// drawn
    VkImageView view() const { return found_.view(); }

private:
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet depths_;
    VkDescriptorSet foundSet_;
    VkDescriptorSet blurredSet_;
    Attachment found_;
    /// Along one way
    Attachment blurred_;
    VkExtent2D whole_{};
    Pipeline find_;
    Pipeline blur_;
};

} // namespace lcd
