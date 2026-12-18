#pragma once

#include "render/device.hpp"

#include <span>

namespace lcd {

/// What shaders read besides vertices: the layouts of sets, and the sets themselves
class Descriptors {
public:
    /// @param sizes how many of each kind all sets together have
    Descriptors(const Device& device, std::uint32_t sets, std::span<const VkDescriptorPoolSize> sizes);
    ~Descriptors();
    Descriptors(const Descriptors&) = delete;
    Descriptors& operator=(const Descriptors&) = delete;

    /// Lasts as long as this does
    VkDescriptorSetLayout layout(std::span<const VkDescriptorSetLayoutBinding> bindings);
    VkDescriptorSet allocate(VkDescriptorSetLayout layout);

    /// The card must not be using the set
    void write(VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type,
               const VkDescriptorBufferInfo& buffer) const;
    void write(VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type,
               const VkDescriptorImageInfo& image) const;

private:
    const Device& device_;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSetLayout> layouts_;
};

} // namespace lcd
