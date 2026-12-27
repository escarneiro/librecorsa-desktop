#include "render/texture_image.hpp"

#include "render/barrier.hpp"

#include <algorithm>
#include <bit>
#include <stdexcept>

namespace lcd {

namespace {

constexpr ImageUse kFresh{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
constexpr ImageUse kCopyTo{VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           VK_ACCESS_2_TRANSFER_WRITE_BIT};
constexpr ImageUse kCopyFrom{VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                             VK_ACCESS_2_TRANSFER_READ_BIT};

VkSamplerAddressMode addressMode(Wrap wrap) {
    switch (wrap) {
    case Wrap::Mirror:
        return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case Wrap::Clamp:
        return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    default:
        return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    }
}

/// @param srgb whether shaders get linear colours of it
VkFormat formatOf(const Image& picture, bool srgb) {
    switch (picture.packing) {
    case Image::Packing::Bc1:
        return srgb ? VK_FORMAT_BC1_RGBA_SRGB_BLOCK : VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case Image::Packing::Bc3:
        return srgb ? VK_FORMAT_BC3_SRGB_BLOCK : VK_FORMAT_BC3_UNORM_BLOCK;
    case Image::Packing::Bc7:
        return srgb ? VK_FORMAT_BC7_SRGB_BLOCK : VK_FORMAT_BC7_UNORM_BLOCK;
    default:
        return srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    }
}

/// Halved until one pixel is left, or as many as its file has
std::uint32_t levelsOf(const Image& picture) {
    if (picture.ktx2)
        return static_cast<std::uint32_t>(picture.ktx2->smaller.size()) + 1;
    return static_cast<std::uint32_t>(
        std::bit_width(static_cast<unsigned>(std::max(picture.width, picture.height))));
}

VkImageSubresourceRange levelsFrom(std::uint32_t first, std::uint32_t count = 1) {
    return {VK_IMAGE_ASPECT_COLOR_BIT, first, count, 0, 1};
}

VkImageSubresourceLayers layers(std::uint32_t level) {
    return {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
}

} // namespace

TextureImage::TextureImage(const Device& device, Upload& upload, const Image& picture,
                           const Texture& settings, Holds holds)
    : device_(device), width_(picture.width), height_(picture.height), levels_(settings.mipmaps ? levelsOf(picture) : 1) {
    if (picture.packing != Image::Packing::Rgba && !device_.readsBlocks())
        throw std::runtime_error("This graphics card can't read the model's KTX2 pictures");
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    // Numbers are read as the file says, as Three.js does
    image.format = formatOf(picture, holds == Holds::Colour || (picture.ktx2 && picture.ktx2->srgb));
    image.extent = {static_cast<std::uint32_t>(picture.width), static_cast<std::uint32_t>(picture.height), 1};
    image.mipLevels = levels_;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!picture.ktx2)
        image.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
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
    view.format = image.format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels_, 0, 1};
    check(vkCreateImageView(device_.handle(), &view, nullptr, &view_), "vkCreateImageView");

    const VkFilter filter = settings.smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = filter;
    sampler.minFilter = filter;
    sampler.mipmapMode = settings.mipmaps ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = addressMode(settings.wrapU);
    sampler.addressModeV = addressMode(settings.wrapV);
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    // Keeps surfaces seen at a slant sharp
    sampler.anisotropyEnable = settings.mipmaps && device_.anisotropy() > 1.0F ? VK_TRUE : VK_FALSE;
    sampler.maxAnisotropy = device_.anisotropy();
    check(vkCreateSampler(device_.handle(), &sampler, nullptr, &sampler_), "vkCreateSampler");

    copy(upload, picture);
}

TextureImage::~TextureImage() {
    vkDestroySampler(device_.handle(), sampler_, nullptr);
    vkDestroyImageView(device_.handle(), view_, nullptr);
    vkDestroyImage(device_.handle(), image_, nullptr);
    vkFreeMemory(device_.handle(), memory_, nullptr);
}

VkDescriptorImageInfo TextureImage::descriptor() const {
    return {sampler_, view_, kShaderRead.layout};
}

VkOffset3D TextureImage::corner(std::uint32_t level) const {
    return {std::max(width_ >> level, 1), std::max(height_ >> level, 1), 1};
}

void TextureImage::replace(VkCommandBuffer commands, VkBuffer from) const {
    // The frame before may still read it
    transition(commands, image_, levelsFrom(0, levels_), kShaderRead, kCopyTo);
    VkBufferImageCopy whole{};
    whole.imageSubresource = layers(0);
    whole.imageExtent = {static_cast<std::uint32_t>(width_), static_cast<std::uint32_t>(height_), 1};
    vkCmdCopyBufferToImage(commands, from, image_, kCopyTo.layout, 1, &whole);
    makeSmaller(commands);
}

void TextureImage::copy(Upload& upload, const Image& picture) const {
    const VkCommandBuffer commands = upload.commands();
    transition(commands, image_, levelsFrom(0, levels_), kFresh, kCopyTo);
    const auto fill = [&](std::uint32_t which, const std::vector<std::uint8_t>& pixels) {
        const VkOffset3D size = corner(which);
        VkBufferImageCopy whole{};
        whole.imageSubresource = layers(which);
        whole.imageExtent = {static_cast<std::uint32_t>(size.x), static_cast<std::uint32_t>(size.y), 1};
        vkCmdCopyBufferToImage(commands, upload.stage(std::as_bytes(std::span(pixels))), image_, kCopyTo.layout, 1,
                               &whole);
    };
    fill(0, picture.pixels);
    if (picture.ktx2) {
        for (std::uint32_t i = 1; i < levels_; i++)
            fill(i, picture.ktx2->smaller[i - 1]);
        transition(commands, image_, levelsFrom(0, levels_), kCopyTo, kShaderRead);
        return;
    }
    makeSmaller(commands);
}

/// Each smaller copy is made from the one before
void TextureImage::makeSmaller(VkCommandBuffer commands) const {
    for (std::uint32_t i = 1; i < levels_; i++) {
        transition(commands, image_, levelsFrom(i - 1), kCopyTo, kCopyFrom);
        VkImageBlit half{};
        half.srcSubresource = layers(i - 1);
        half.srcOffsets[1] = corner(i - 1);
        half.dstSubresource = layers(i);
        half.dstOffsets[1] = corner(i);
        vkCmdBlitImage(commands, image_, kCopyFrom.layout, image_, kCopyTo.layout, 1, &half,
                       VK_FILTER_LINEAR);
        transition(commands, image_, levelsFrom(i - 1), kCopyFrom, kShaderRead);
    }
    transition(commands, image_, levelsFrom(levels_ - 1), kCopyTo, kShaderRead);
}

} // namespace lcd
