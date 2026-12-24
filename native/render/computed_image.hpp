#pragma once

#include "render/device.hpp"

namespace lcd {

/// A picture that compute shaders make, of light of any brightness. Shaders find it in the layout
/// VK_IMAGE_LAYOUT_GENERAL while it is made and kShaderRead's once it is done; changing that is the maker's
/// part.
class ComputedImage {
public:
    /// One picture, or the six sides of everything around
    enum class Shape { Flat, Cube };

    /// @param size its width and height
    /// @param levels how many copies there are, each half as wide as the one before
    /// @param drawnTo whether the sides of its first level are drawn to as well
    ComputedImage(const Device& device, Shape shape, std::uint32_t size, std::uint32_t levels,
                  bool drawnTo = false);
    ~ComputedImage();
    ComputedImage(const ComputedImage&) = delete;
    ComputedImage& operator=(const ComputedImage&) = delete;

    VkImage image() const { return image_; }
    std::uint32_t size() const { return size_; }
    std::uint32_t levels() const { return levels_; }
    /// All of it
    VkImageSubresourceRange range() const { return {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels_, 0, layers_}; }
    /// Every side of one level
    VkImageSubresourceLayers level(std::uint32_t which) const {
        return {VK_IMAGE_ASPECT_COLOR_BIT, which, 0, layers_};
    }

    /// To look things up in it, blended: VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
    VkDescriptorImageInfo reading(VkImageLayout layout) const { return {sampler_, whole_, layout}; }
    /// To write one level: VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, an image2DArray
    VkDescriptorImageInfo writing(std::uint32_t level) const {
        return {VK_NULL_HANDLE, single_[level], VK_IMAGE_LAYOUT_GENERAL};
    }

    /// To draw to one side of the first level
    VkImageView side(std::uint32_t which) const { return sides_.at(which); }

private:
    VkImageView createView(VkImageViewType type, const VkImageSubresourceRange& range) const;

    const Device& device_;
    std::uint32_t size_;
    std::uint32_t levels_;
    std::uint32_t layers_;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView whole_ = VK_NULL_HANDLE;
    std::vector<VkImageView> single_;
    std::vector<VkImageView> sides_;
    VkSampler sampler_ = VK_NULL_HANDLE;
};

} // namespace lcd
