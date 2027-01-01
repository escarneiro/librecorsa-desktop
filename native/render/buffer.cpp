#include "render/buffer.hpp"

#include <cstring>
#include <stdexcept>

namespace lcd {

namespace {

std::uint32_t memoryFor(const Device& device, std::uint32_t allowed, Buffer::Memory memory) {
    constexpr VkMemoryPropertyFlags kMapped =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (memory == Buffer::Memory::Card)
        return device.memoryType(allowed, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    // Without the processor's cache reading is many times slower, but it works
    if (memory == Buffer::Memory::Read)
        if (const auto cached = device.findMemoryType(allowed, kMapped | VK_MEMORY_PROPERTY_HOST_CACHED_BIT))
            return *cached;
    return device.memoryType(allowed, kMapped);
}

} // namespace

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
    allocation.memoryTypeIndex = memoryFor(device_, needs.memoryTypeBits, memory);
    check(vkAllocateMemory(device_.handle(), &allocation, nullptr, &memory_), "vkAllocateMemory");
    check(vkBindBufferMemory(device_.handle(), buffer_, memory_, 0), "vkBindBufferMemory");
    if (memory != Memory::Card)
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

std::span<const std::byte> Buffer::read() const {
    if (mapped_ == nullptr)
        throw std::logic_error("Buffer::read of the card's own memory");
    return {static_cast<const std::byte*>(mapped_), static_cast<std::size_t>(size_)};
}

} // namespace lcd
