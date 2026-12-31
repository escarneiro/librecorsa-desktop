#pragma once

#include "render/vulkan.hpp"

#include <optional>
#include <string>

namespace lcd {

/// The graphics card in use: the logical device and the one queue that draws, computes and presents
class Device {
public:
    /// Takes the best card that can draw to `surface`.
    /// @throws std::runtime_error when there is none
    Device(VkInstance instance, VkSurfaceKHR surface);
    ~Device();
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    VkDevice handle() const { return device_; }
    VkPhysicalDevice physical() const { return physical_; }
    VkQueue queue() const { return queue_; }
    std::uint32_t queueFamily() const { return queueFamily_; }
    const std::string& name() const { return name_; }
    /// Where the card sits in the computer, as "0000:03:00.0"; empty when the driver doesn't say
    const std::string& pciAddress() const { return pciAddress_; }
    /// How many samples a slanted texture may take (VkSamplerCreateInfo::maxAnisotropy); 1 when it can't
    float anisotropy() const { return anisotropy_; }
    /// Whether it reads pictures packed in blocks (BC1 to BC7), as every desktop's card does
    bool readsBlocks() const { return readsBlocks_; }
    /// Whether it can multiply a picture by one colour and add another to it at once, as every desktop's card
    /// can
    bool blendsThrough() const { return blendsThrough_; }
    /// The most pixels an image may have on a side
    std::uint32_t largestImage() const { return largestImage_; }

    /// A kind of memory out of `allowed` (VkMemoryRequirements::memoryTypeBits) with these properties.
    /// @throws std::runtime_error when there is none
    std::uint32_t memoryType(std::uint32_t allowed, VkMemoryPropertyFlags properties) const;
    /// The same, or nothing if the card has none
    std::optional<std::uint32_t> findMemoryType(std::uint32_t allowed,
                                                VkMemoryPropertyFlags properties) const;

    /// Returns when the card has finished everything it was given
    void waitIdle() const;

private:
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    std::uint32_t queueFamily_ = 0;
    std::string name_;
    std::string pciAddress_;
    float anisotropy_ = 1.0F;
    bool readsBlocks_ = false;
    bool blendsThrough_ = false;
    std::uint32_t largestImage_ = 0;
};

} // namespace lcd
