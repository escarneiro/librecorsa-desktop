#include "render/descriptors.hpp"

namespace lcd {

namespace {

VkWriteDescriptorSet writeTo(VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type) {
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = type;
    return write;
}

} // namespace

Descriptors::Descriptors(const Device& device, std::uint32_t sets,
                         std::span<const VkDescriptorPoolSize> sizes)
    : device_(device) {
    VkDescriptorPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    info.maxSets = sets;
    info.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
    info.pPoolSizes = sizes.data();
    check(vkCreateDescriptorPool(device_.handle(), &info, nullptr, &pool_), "vkCreateDescriptorPool");
}

Descriptors::~Descriptors() {
    vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    for (VkDescriptorSetLayout layout : layouts_)
        vkDestroyDescriptorSetLayout(device_.handle(), layout, nullptr);
}

VkDescriptorSetLayout Descriptors::layout(std::span<const VkDescriptorSetLayoutBinding> bindings) {
    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = static_cast<std::uint32_t>(bindings.size());
    info.pBindings = bindings.data();
    VkDescriptorSetLayout out = VK_NULL_HANDLE;
    check(vkCreateDescriptorSetLayout(device_.handle(), &info, nullptr, &out), "vkCreateDescriptorSetLayout");
    layouts_.push_back(out);
    return out;
}

VkDescriptorSet Descriptors::allocate(VkDescriptorSetLayout layout) {
    VkDescriptorSetAllocateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    info.descriptorPool = pool_;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &layout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    check(vkAllocateDescriptorSets(device_.handle(), &info, &set), "vkAllocateDescriptorSets");
    return set;
}

void Descriptors::write(VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type,
                        const VkDescriptorBufferInfo& buffer) const {
    VkWriteDescriptorSet info = writeTo(set, binding, type);
    info.pBufferInfo = &buffer;
    vkUpdateDescriptorSets(device_.handle(), 1, &info, 0, nullptr);
}

void Descriptors::write(VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type,
                        const VkDescriptorImageInfo& image) const {
    VkWriteDescriptorSet info = writeTo(set, binding, type);
    info.pImageInfo = &image;
    vkUpdateDescriptorSets(device_.handle(), 1, &info, 0, nullptr);
}

} // namespace lcd
