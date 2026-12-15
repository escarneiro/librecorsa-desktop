#pragma once

#include "render/device.hpp"

namespace lcd {

/// The images shown in the window, one after another. Made again whenever the window's size changes.
class Swapchain {
public:
    struct Image {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        /// Signalled when drawing is done, for presenting. One per image: only getting the image again shows
        /// that the screen has finished with it.
        VkSemaphore drawn = VK_NULL_HANDLE;
    };

    Swapchain(const Device& device, VkSurfaceKHR surface);
    ~Swapchain();
    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;

    /// Makes the images for a window of `windowSize` pixels. Waits for the card first.
    /// @returns false when the window has no area now (minimised), and there is nothing to draw to
    bool create(VkExtent2D windowSize);

    VkSwapchainKHR handle() const { return swapchain_; }
    VkExtent2D extent() const { return extent_; }
    VkFormat format() const { return format_.format; }
    const Image& image(std::uint32_t index) const { return images_[index]; }

private:
    void destroyImages();

    const Device& device_;
    VkSurfaceKHR surface_;
    VkSurfaceFormatKHR format_{};
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkExtent2D extent_{};
    std::vector<Image> images_;
};

} // namespace lcd
