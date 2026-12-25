#include "render/buffer.hpp"

#include <cstring>
#include <stdexcept>

namespace lcd {

Buffer::Buffer(const Device& device, VkDeviceSize size, VkBufferUsageFlags usage, Memory memory)
    : device_(device), size_(size) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    check(vkCreateBuffer(device_.handle(), &info, nullptr, &buffer_), "vkCreateBuffer");

    VkMemoryRequirements needs{};
    vkGetBufferMemoryRequirements(device_.handle(), buffer_, &needs);
    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = needs.size;
    allocation.memoryTypeIndex = device_.memoryType(
        needs.memoryTypeBits,
        memory == Memory::Card ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
                               : VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkAllocateMemory(device_.handle(), &allocation, nullptr, &memory_), "vkAllocateMemory");
    check(vkBindBufferMemory(device_.handle(), buffer_, memory_, 0), "vkBindBufferMemory");
    if (memory == Memory::Shared)
        check(vkMapMemory(device_.handle(), memory_, 0, VK_WHOLE_SIZE, 0, &mapped_), "vkMapMemory");
}

Buffer::~Buffer() {
    vkDestroyBuffer(device_.handle(), buffer_, nullptr);
    vkFreeMemory(device_.handle(), memory_, nullptr);
}

void Buffer::write(std::span<const std::byte> data, VkDeviceSize at) {
    if (mapped_ == nullptr || at > size_ || data.size() > size_ - at)
        throw std::logic_error("Buffer::write outside the buffer");
    std::memcpy(static_cast<std::byte*>(mapped_) + at, data.data(), data.size());
}

} // namespace lcd
