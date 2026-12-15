#pragma once

#include "render/device.hpp"

namespace lcd {

/// How far away each pixel is. Reversed: 1 is near and 0 far away, which spreads a float's precision evenly
/// over the kilometres of a circuit. So it is cleared to 0, and what is nearer is greater.
class DepthBuffer {
public:
    static constexpr VkFormat kFormat = VK_FORMAT_D32_SFLOAT;
    static constexpr float kFarthest = 0.0F;
    static constexpr VkCompareOp kNearer = VK_COMPARE_OP_GREATER;

    explicit DepthBuffer(const Device& device) : device_(device) {}
    ~DepthBuffer();
    DepthBuffer(const DepthBuffer&) = delete;
    DepthBuffer& operator=(const DepthBuffer&) = delete;

    /// Makes it this big, unless it is already. The card must not be using it.
    void resize(VkExtent2D extent);

    VkImage image() const { return image_; }
    VkImageView view() const { return view_; }

private:
    void destroy();

    const Device& device_;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkExtent2D extent_{};
};

} // namespace lcd
