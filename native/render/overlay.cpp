#include "render/overlay.hpp"

#include "render/barrier.hpp"

namespace lcd {

namespace {

#include "shaders/overlay.frag.h"
#include "shaders/picture.vert.h"

} // namespace

Overlay::Overlay(const Device& device, VkFormat colourFormat)
    : device_(device),
      picture_(device, kFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
               VK_IMAGE_ASPECT_COLOR_BIT) {
    VkDescriptorSetLayoutBinding binding{};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = 1;
    layout.pBindings = &binding;
    check(vkCreateDescriptorSetLayout(device_.handle(), &layout, nullptr, &layout_),
          "vkCreateDescriptorSetLayout");

    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = 1;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    check(vkCreateDescriptorPool(device_.handle(), &pool, nullptr, &pool_), "vkCreateDescriptorPool");
    VkDescriptorSetAllocateInfo set{};
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    set.descriptorPool = pool_;
    set.descriptorSetCount = 1;
    set.pSetLayouts = &layout_;
    check(vkAllocateDescriptorSets(device_.handle(), &set, &descriptors_), "vkAllocateDescriptorSets");

    PipelineOptions options;
    options.vertex = picture_vert;
    options.fragment = overlay_frag;
    options.colourFormat = colourFormat;
    options.hasDepth = false;
    options.blend = true;
    options.descriptors = std::span(&layout_, 1);
    pipeline_.emplace(device_, options);
}

Overlay::~Overlay() {
    vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), layout_, nullptr);
}

void Overlay::resize(VkExtent2D extent) {
    if (!picture_.resize(extent))
        return;
    version_++;
    VkDescriptorImageInfo image{};
    image.imageView = picture_.view();
    image.imageLayout = kShaderRead.layout;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = descriptors_;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);
}

void Overlay::beginReading(VkCommandBuffer commands) const {
    transition(commands, picture_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kColourTarget, kShaderRead);
}

void Overlay::endReading(VkCommandBuffer commands) const {
    transition(commands, picture_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kShaderRead, kColourTarget);
}

void Overlay::draw(VkCommandBuffer commands) const {
    pipeline_->bind(commands);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_->layout(), 0, 1,
                            &descriptors_, 0, nullptr);
    vkCmdDraw(commands, 3, 1, 0, 0);
}

} // namespace lcd
