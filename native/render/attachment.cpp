#include "render/attachment.hpp"

namespace lcd {

Attachment::~Attachment() {
    destroy();
}

void Attachment::destroy() {
    vkDestroyImageView(device_.handle(), view_, nullptr);
    vkDestroyImage(device_.handle(), image_, nullptr);
    vkFreeMemory(device_.handle(), memory_, nullptr);
    view_ = VK_NULL_HANDLE;
    image_ = VK_NULL_HANDLE;
    memory_ = VK_NULL_HANDLE;
    extent_ = {};
}

void Attachment::setSamples(VkSampleCountFlagBits samples) {
    if (samples == samples_)
        return;
    destroy();
    samples_ = samples;
}

bool Attachment::resize(VkExtent2D extent) {
    if (extent.width == extent_.width && extent.height == extent_.height)
        return false;
    destroy();

    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = format_;
    image.extent = {extent.width, extent.height, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = samples_;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = usage_;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    check(vkCreateImage(device_.handle(), &image, nullptr, &image_), "vkCreateImage");

    VkMemoryRequirements needs{};
    vkGetImageMemoryRequirements(device_.handle(), image_, &needs);
    VkMemoryAllocateInfo memory{};
    memory.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    memory.allocationSize = needs.size;
    memory.memoryTypeIndex = device_.memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    check(vkAllocateMemory(device_.handle(), &memory, nullptr, &memory_), "vkAllocateMemory");
    check(vkBindImageMemory(device_.handle(), image_, memory_, 0), "vkBindImageMemory");

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = image_;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format_;
    view.subresourceRange = {aspect_, 0, 1, 0, 1};
    check(vkCreateImageView(device_.handle(), &view, nullptr, &view_), "vkCreateImageView");
    extent_ = extent;
    return true;
}

} // namespace lcd
