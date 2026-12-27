#include "render/computed_image.hpp"

namespace lcd {

namespace {

// Every card can both write this in a compute shader and blend it
constexpr VkFormat kFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

} // namespace

ComputedImage::ComputedImage(const Device& device, Shape shape, std::uint32_t size, std::uint32_t levels,
                             bool drawnTo)
    : device_(device), size_(size), levels_(levels), layers_(shape == Shape::Cube ? 6 : 1) {
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.flags = shape == Shape::Cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = kFormat;
    image.extent = {size_, size_, 1};
    image.mipLevels = levels_;
    image.arrayLayers = layers_;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                  VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                  (drawnTo ? VkImageUsageFlags{VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT} : 0U);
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

    whole_ = createView(shape == Shape::Cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D, range());
    for (std::uint32_t i = 0; i < levels_; i++)
        single_.push_back(
            createView(VK_IMAGE_VIEW_TYPE_2D_ARRAY, {VK_IMAGE_ASPECT_COLOR_BIT, i, 1, 0, layers_}));
    for (std::uint32_t i = 0; drawnTo && i < layers_; i++)
        sides_.push_back(createView(VK_IMAGE_VIEW_TYPE_2D, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, i, 1}));

    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = VK_FILTER_LINEAR;
    sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    check(vkCreateSampler(device_.handle(), &sampler, nullptr, &sampler_), "vkCreateSampler");
}

ComputedImage::~ComputedImage() {
    vkDestroySampler(device_.handle(), sampler_, nullptr);
    for (VkImageView view : single_)
        vkDestroyImageView(device_.handle(), view, nullptr);
    for (VkImageView view : sides_)
        vkDestroyImageView(device_.handle(), view, nullptr);
    vkDestroyImageView(device_.handle(), whole_, nullptr);
    vkDestroyImage(device_.handle(), image_, nullptr);
    vkFreeMemory(device_.handle(), memory_, nullptr);
}

VkImageView ComputedImage::createView(VkImageViewType type, const VkImageSubresourceRange& range) const {
    VkImageViewCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.image = image_;
    info.viewType = type;
    info.format = kFormat;
    info.subresourceRange = range;
    VkImageView view = VK_NULL_HANDLE;
    check(vkCreateImageView(device_.handle(), &info, nullptr, &view), "vkCreateImageView");
    return view;
}

} // namespace lcd
