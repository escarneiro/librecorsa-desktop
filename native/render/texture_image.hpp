#pragma once

#include "content/model.hpp"
#include "render/upload.hpp"

namespace lcd {

/// A picture on the card, and how shaders read it
class TextureImage {
public:
    enum class Holds {
        /// sRGB, as pictures are stored; shaders get linear colours
        Colour,
        /// Numbers, such as directions
        Data
    };

    /// @param upload is given the copying to do; the texture may be used once it has finished
    /// @param settings how to repeat and smooth it; its `image` is not looked at
    TextureImage(const Device& device, Upload& upload, const Image& picture, const Texture& settings,
                 Holds holds);
    ~TextureImage();
    TextureImage(const TextureImage&) = delete;
    TextureImage& operator=(const TextureImage&) = delete;

    /// For a descriptor of VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
    VkDescriptorImageInfo descriptor() const;
    /// Another picture of the same size and packing in its place, from here on in the commands
    /// @param from holds its pixels until the commands are done
    void replace(VkCommandBuffer commands, VkBuffer from) const;
    VkDeviceSize bytes() const { return static_cast<VkDeviceSize>(width_) * static_cast<VkDeviceSize>(height_) * 4; }

private:
    void copy(Upload& upload, const Image& picture) const;
    void makeSmaller(VkCommandBuffer commands) const;
    VkOffset3D corner(std::uint32_t level) const;

    const Device& device_;
    int width_;
    int height_;
    std::uint32_t levels_;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
};

} // namespace lcd
