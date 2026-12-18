#include "render/swapchain.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace lcd {

namespace {

VkSurfaceFormatKHR chooseFormat(const Device& device, VkSurfaceKHR surface) {
    const auto formats = listOf<VkSurfaceFormatKHR>([&](std::uint32_t* count, VkSurfaceFormatKHR* out) {
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(device.physical(), surface, count, out),
              "vkGetPhysicalDeviceSurfaceFormatsKHR");
    });
    if (formats.empty())
        throw std::runtime_error("The window takes no image format");
    // The card converts linear colours to sRGB as it writes these
    for (const VkFormat wanted : {VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB})
        for (const VkSurfaceFormatKHR& f : formats)
            if (f.format == wanted && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                return f;
    return formats.front();
}

VkCompositeAlphaFlagBitsKHR chooseAlpha(VkCompositeAlphaFlagsKHR supported) {
    for (const auto wanted : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                              VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR})
        if ((supported & static_cast<VkCompositeAlphaFlagsKHR>(wanted)) != 0)
            return wanted;
    return VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
}

} // namespace

Swapchain::Swapchain(const Device& device, VkSurfaceKHR surface)
    : device_(device), surface_(surface), format_(chooseFormat(device, surface)) {}

Swapchain::~Swapchain() {
    device_.waitIdle();
    destroyImages();
    vkDestroySwapchainKHR(device_.handle(), swapchain_, nullptr);
}

void Swapchain::destroyImages() {
    for (const Image& i : images_) {
        vkDestroyImageView(device_.handle(), i.view, nullptr);
        vkDestroySemaphore(device_.handle(), i.drawn, nullptr);
    }
    images_.clear();
}

bool Swapchain::create(VkExtent2D windowSize) {
    VkSurfaceCapabilitiesKHR can{};
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device_.physical(), surface_, &can),
          "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    // X11 and Windows say the size; Wayland leaves it to us
    VkExtent2D extent = can.currentExtent;
    if (extent.width == std::numeric_limits<std::uint32_t>::max())
        extent = {std::clamp(windowSize.width, can.minImageExtent.width, can.maxImageExtent.width),
                  std::clamp(windowSize.height, can.minImageExtent.height, can.maxImageExtent.height)};
    if (extent.width == 0 || extent.height == 0 || windowSize.width == 0 || windowSize.height == 0)
        return false;

    device_.waitIdle();
    const VkSwapchainKHR old = swapchain_;
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = surface_;
    info.minImageCount = can.minImageCount + 1;
    if (can.maxImageCount != 0)
        info.minImageCount = std::min(info.minImageCount, can.maxImageCount);
    info.imageFormat = format_.format;
    info.imageColorSpace = format_.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = can.currentTransform;
    info.compositeAlpha = chooseAlpha(can.supportedCompositeAlpha);
    // In step with the screen. Every driver has this one.
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    info.oldSwapchain = old;
    VkSwapchainKHR made = VK_NULL_HANDLE;
    check(vkCreateSwapchainKHR(device_.handle(), &info, nullptr, &made), "vkCreateSwapchainKHR");
    destroyImages();
    vkDestroySwapchainKHR(device_.handle(), old, nullptr);
    swapchain_ = made;
    extent_ = extent;

    const auto images = listOf<VkImage>([&](std::uint32_t* count, VkImage* out) {
        check(vkGetSwapchainImagesKHR(device_.handle(), swapchain_, count, out), "vkGetSwapchainImagesKHR");
    });
    for (VkImage image : images) {
        Image& i = images_.emplace_back();
        i.image = image;
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format_.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device_.handle(), &view, nullptr, &i.view), "vkCreateImageView");
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        check(vkCreateSemaphore(device_.handle(), &semaphore, nullptr, &i.drawn), "vkCreateSemaphore");
    }
    return true;
}

} // namespace lcd
