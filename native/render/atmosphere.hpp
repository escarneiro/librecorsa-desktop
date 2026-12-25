#pragma once

#include "render/descriptors.hpp"
#include "render/sampler.hpp"
#include "render/table_image.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <span>

namespace lcd {

/// What the air scatters and lets through, worked out beforehand (tools/atmosphere-reference.ts): half
/// floats, four to a texel, the tables one after the other
struct AtmosphereTables {
    static constexpr VkExtent3D kTransmittance{256, 64, 1};
    static constexpr VkExtent3D kIrradiance{64, 16, 1};
    /// Of 32 heights the lowest, up to 9 km, over the highest clouds
    static constexpr VkExtent3D kScattering{256, 128, 13};

    std::span<const std::byte> transmittance;
    std::span<const std::byte> irradiance;
    std::span<const std::byte> scattering;
};
AtmosphereTables atmosphereTables();

/// Those tables on the card, for atmosphere_tables.glsl
class Atmosphere {
public:
    explicit Atmosphere(const Device& device);

    /// Bindings 0 to 2, of one texture each
    static constexpr std::uint32_t kBindings = 3;
    static std::array<VkDescriptorSetLayoutBinding, kBindings> bindings(VkShaderStageFlags stage);
    void write(const Descriptors& descriptors, VkDescriptorSet set) const;

private:
    SmoothSampler sampler_;
    std::array<std::unique_ptr<TableImage>, kBindings> tables_;
};

} // namespace lcd
