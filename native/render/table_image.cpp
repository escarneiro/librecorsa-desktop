#include "render/table_image.hpp"

#include "render/barrier.hpp"

#include <algorithm>

namespace lcd {

namespace {

constexpr ImageUse kFresh{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
constexpr ImageUse kFilled{VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           VK_ACCESS_2_TRANSFER_WRITE_BIT};
constexpr ImageUse kCopied{VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           VK_ACCESS_2_TRANSFER_READ_BIT};

void makeSmaller(VkCommandBuffer commands, VkImage image, VkExtent3D size, std::uint32_t levels) {
    const auto corner = [&](std::uint32_t level) {
        return VkOffset3D{std::max(static_cast<std::int32_t>(size.width >> level), 1),
                          std::max(static_cast<std::int32_t>(size.height >> level), 1), 1};
    };
    for (std::uint32_t i = 1; i < levels; i++) {
        transition(commands, image, {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 1, 0, 1}, kFilled, kCopied);
        VkImageBlit2 half{};
        half.sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2;
        half.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
        half.srcOffsets[1] = corner(i - 1);
        half.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
        half.dstOffsets[1] = corner(i);
        VkBlitImageInfo2 blit{};
        blit.sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2;
        blit.srcImage = image;
        blit.srcImageLayout = kCopied.layout;
        blit.dstImage = image;
        blit.dstImageLayout = kFilled.layout;
        blit.regionCount = 1;
        blit.pRegions = &half;
        blit.filter = VK_FILTER_LINEAR;
        vkCmdBlitImage2(commands, &blit);
        transition(commands, image, {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 1, 0, 1}, kCopied, kShaderRead);
    }
}

} // namespace

TableImage::TableImage(const Device& device, Upload& upload, VkFormat format, VkExtent3D size,
                       std::span<const std::byte> texels, std::uint32_t levels)
    : device_(device) {
    const bool deep = size.depth > 1;
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = deep ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    image.format = format;
    image.extent = size;
    image.mipLevels = levels;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                  (levels > 1 ? VkImageUsageFlags{VK_IMAGE_USAGE_TRANSFER_SRC_BIT} : 0U);
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    check(vkCreateImage(device_.handle(), &image, nullptr, &image_), "vkCreateImage");
    try {
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(device_.handle(), image_, &needs);
        VkMemoryAllocateInfo memory{};
        memory.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        memory.allocationSize = needs.size;
        memory.memoryTypeIndex =
            device_.memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device_.handle(), &memory, nullptr, &memory_), "vkAllocateMemory");
        check(vkBindImageMemory(device_.handle(), image_, memory_, 0), "vkBindImageMemory");

        const VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = image_;
        view.viewType = deep ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = whole;
        check(vkCreateImageView(device_.handle(), &view, nullptr, &view_), "vkCreateImageView");

        transition(upload.commands(), image_, whole, kFresh, kFilled);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = size;
        vkCmdCopyBufferToImage(upload.commands(), upload.stage(texels), image_, kFilled.layout, 1, &copy);
        makeSmaller(upload.commands(), image_, size, levels);
        transition(upload.commands(), image_, {VK_IMAGE_ASPECT_COLOR_BIT, levels - 1, 1, 0, 1}, kFilled,
                   kShaderRead);
    } catch (...) {
        destroy();
        throw;
    }
}

TableImage::~TableImage() {
    destroy();
}

void TableImage::destroy() {
    vkDestroyImageView(device_.handle(), view_, nullptr);
    vkDestroyImage(device_.handle(), image_, nullptr);
    vkFreeMemory(device_.handle(), memory_, nullptr);
}

VkDescriptorImageInfo TableImage::reading(VkSampler sampler) const {
    return {sampler, view_, kShaderRead.layout};
}

} // namespace lcd
