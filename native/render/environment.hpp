#pragma once

#include "render/daylight.hpp"
#include "render/environment_map.hpp"

#include <optional>

namespace lcd {

/// What surfaces reflect: the sky and the ground around, without the sun itself
class Environment {
public:
    explicit Environment(const Device& device);

    /// Makes the picture of the sky again. To be called before the first use, and outside rendering.
    void renew(VkCommandBuffer commands, const SkyLight& light);

    /// Everything around, blurrier with every level (a samplerCube): level 0 for a mirror, the last for a
    /// surface as rough as can be, which is also what light falls on a matt one
    VkDescriptorImageInfo surroundings() const { return surroundings_.reflected(); }
    /// By roughness and how squarely a surface is seen: how much of that it reflects (reflection_table.comp)
    VkDescriptorImageInfo reflectionTable() const;

private:
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    ComputePipeline makeSky_;
    EnvironmentMap surroundings_;
    VkDescriptorSet sky_;
    ComputedImage table_;
};

} // namespace lcd
