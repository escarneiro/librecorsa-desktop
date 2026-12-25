#include "render/atmosphere.hpp"

#include "embedded/kAtmosphere.hpp"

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

Atmosphere::Atmosphere(const Device& device) : sampler_(device) {
    const Tables from = atmosphereTables();
    Upload upload(device);
    const auto make = [&](VkExtent3D size, std::span<const std::byte> texels) {
        return std::make_unique<TableImage>(device, upload, kFormat, size, texels);
    };
    tables_ = {make(Tables::kTransmittance, from.transmittance), make(Tables::kIrradiance, from.irradiance),
               make(Tables::kScattering, from.scattering)};
    upload.finish();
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
                          tables_[i]->reading(sampler_.handle()));
}

} // namespace lcd
