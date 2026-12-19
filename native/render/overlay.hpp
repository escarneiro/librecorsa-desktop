#pragma once

#include "render/attachment.hpp"
#include "render/device.hpp"

namespace lcd {

/// A picture laid over the scene, pixel for pixel, for someone else to draw: the interface. ToneMap shows it.
/// Between frames its image is in VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, which is also how whoever draws
/// to it has to leave it.
class Overlay {
public:
    /// sRGB colours multiplied by their alpha, stored as they are
    static constexpr VkFormat kFormat = VK_FORMAT_R8G8B8A8_UNORM;

    explicit Overlay(const Device& device);
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;

    /// The card must not be using it
    void resize(VkExtent2D extent);
    const Attachment& picture() const { return picture_; }
    /// Goes up whenever the image is another one, which has to be drawn anew
    unsigned version() const { return version_; }

    /// Around the frame's rendering: the image is read in between
    void beginReading(VkCommandBuffer commands) const;
    void endReading(VkCommandBuffer commands) const;
    /// For a fragment shader to read the image with: one sampled image, binding 0
    VkDescriptorSetLayout layout() const { return layout_; }
    VkDescriptorSet set() const { return descriptors_; }

private:
    const Device& device_;
    Attachment picture_;
    unsigned version_ = 0;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet descriptors_ = VK_NULL_HANDLE;
};

} // namespace lcd
