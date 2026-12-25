#pragma once

#include "render/upload.hpp"

#include <cstddef>
#include <span>

namespace lcd {

/// Numbers on the card, filled once, that shaders look up: in a plane, or in a box if it is deep
class TableImage {
public:
    /// @param upload is given the copying to do; the table may be used once it has finished
    /// @param levels how many copies there are, each half as wide as the one before; of a plane only
    TableImage(const Device& device, Upload& upload, VkFormat format, VkExtent3D size,
               std::span<const std::byte> texels, std::uint32_t levels = 1);
    ~TableImage();
    TableImage(const TableImage&) = delete;
    TableImage& operator=(const TableImage&) = delete;

    /// For a descriptor of VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
    VkDescriptorImageInfo reading(VkSampler sampler) const;

private:
    void destroy();

    const Device& device_;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
};

} // namespace lcd
