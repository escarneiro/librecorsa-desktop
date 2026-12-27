#pragma once

#include "render/device.hpp"

#include <cstddef>
#include <span>

namespace lcd {

/// Memory for anything but pictures
class Buffer {
public:
    enum class Memory {
        /// The card's own, filled through Upload
        Card,
        /// Written by the program directly, at any time
        Shared
    };

    /// @param size in bytes, more than 0
    Buffer(const Device& device, VkDeviceSize size, VkBufferUsageFlags usage, Memory memory);
    ~Buffer();
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    VkBuffer handle() const { return buffer_; }
    VkDeviceSize size() const { return size_; }
    /// For Memory::Shared. The card must not be reading it. `data` has to fit.
    /// @param at from the buffer's start on (bytes)
    void write(std::span<const std::byte> data, VkDeviceSize at = 0);

private:
    const Device& device_;
    VkDeviceSize size_;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    void* mapped_ = nullptr;
};

} // namespace lcd
