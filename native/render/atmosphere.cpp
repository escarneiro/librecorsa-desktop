#include "render/atmosphere.hpp"

#include "embedded/kAtmosphere.hpp"
#include "render/barrier.hpp"

namespace lcd {

namespace {

constexpr VkFormat kFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

constexpr std::size_t bytes(VkExtent3D size) {
    return std::size_t{8} * size.width * size.height * size.depth;
}

using Tables = AtmosphereTables;
static_assert(sizeof kAtmosphere ==
              bytes(Tables::kTransmittance) + bytes(Tables::kIrradiance) + bytes(Tables::kScattering));

} // namespace

AtmosphereTables atmosphereTables() {
    const std::span<const std::byte> all = std::as_bytes(std::span(kAtmosphere));
    const std::size_t first = bytes(Tables::kTransmittance);
    const std::size_t second = bytes(Tables::kIrradiance);
    return {all.first(first), all.subspan(first, second), all.subspan(first + second)};
}

Atmosphere::Atmosphere(const Device& device) : device_(device), sampler_(device) {
    const Tables from = atmosphereTables();
    try {
        Upload upload(device);
        make(tables_[0], upload, Tables::kTransmittance, from.transmittance);
        make(tables_[1], upload, Tables::kIrradiance, from.irradiance);
        make(tables_[2], upload, Tables::kScattering, from.scattering);
        upload.finish();
    } catch (...) {
        destroy();
        throw;
    }
}

Atmosphere::~Atmosphere() {
    destroy();
}

void Atmosphere::destroy() {
    for (const Table& t : tables_) {
        vkDestroyImageView(device_.handle(), t.view, nullptr);
        vkDestroyImage(device_.handle(), t.image, nullptr);
        vkFreeMemory(device_.handle(), t.memory, nullptr);
    }
}

void Atmosphere::make(Table& table, Upload& upload, VkExtent3D size,
                      std::span<const std::byte> texels) const {
    const bool deep = size.depth > 1;
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = deep ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    image.format = kFormat;
    image.extent = size;
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    check(vkCreateImage(device_.handle(), &image, nullptr, &table.image), "vkCreateImage");

    VkMemoryRequirements needs{};
    vkGetImageMemoryRequirements(device_.handle(), table.image, &needs);
    VkMemoryAllocateInfo memory{};
    memory.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    memory.allocationSize = needs.size;
    memory.memoryTypeIndex = device_.memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    check(vkAllocateMemory(device_.handle(), &memory, nullptr, &table.memory), "vkAllocateMemory");
    check(vkBindImageMemory(device_.handle(), table.image, table.memory, 0), "vkBindImageMemory");

    constexpr VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = table.image;
    view.viewType = deep ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
    view.format = kFormat;
    view.subresourceRange = whole;
    check(vkCreateImageView(device_.handle(), &view, nullptr, &table.view), "vkCreateImageView");

    constexpr ImageUse fresh{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
    constexpr ImageUse filled{VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                              VK_ACCESS_2_TRANSFER_WRITE_BIT};
    transition(upload.commands(), table.image, whole, fresh, filled);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = size;
    vkCmdCopyBufferToImage(upload.commands(), upload.stage(texels), table.image, filled.layout, 1, &copy);
    transition(upload.commands(), table.image, whole, filled, kShaderRead);
}

std::array<VkDescriptorSetLayoutBinding, Atmosphere::kBindings>
Atmosphere::bindings(VkShaderStageFlags stage) {
    std::array<VkDescriptorSetLayoutBinding, kBindings> out{};
    for (std::uint32_t i = 0; i < kBindings; i++)
        out[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, stage, nullptr};
    return out;
}

void Atmosphere::write(const Descriptors& descriptors, VkDescriptorSet set) const {
    for (std::uint32_t i = 0; i < kBindings; i++)
        descriptors.write(set, i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                          VkDescriptorImageInfo{sampler_.handle(), tables_[i].view, kShaderRead.layout});
}

} // namespace lcd
