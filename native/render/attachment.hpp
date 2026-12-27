#pragma once

#include "render/device.hpp"

namespace lcd {

/// An image on the card that is drawn to
class Attachment {
public:
    Attachment(const Device& device, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
               VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT)
        : device_(device), format_(format), usage_(usage), aspect_(aspect), samples_(samples) {}
    ~Attachment();
    Attachment(const Attachment&) = delete;
    Attachment& operator=(const Attachment&) = delete;

    /// Makes it this big; its contents are lost. The card must not be using it.
    /// @returns false when it had that size already, and nothing changed
    bool resize(VkExtent2D extent);
    /// It then has no size until resize(), if it had other samples. The card must not be using it.
    void setSamples(VkSampleCountFlagBits samples);

    VkImage image() const { return image_; }
    VkImageView view() const { return view_; }
    VkExtent2D extent() const { return extent_; }
    VkSampleCountFlagBits samples() const { return samples_; }

private:
    void destroy();

    const Device& device_;
    VkFormat format_;
    VkImageUsageFlags usage_;
    VkImageAspectFlags aspect_;
    VkSampleCountFlagBits samples_;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkExtent2D extent_{};
};

} // namespace lcd
