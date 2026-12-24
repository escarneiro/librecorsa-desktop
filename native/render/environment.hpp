#pragma once

#include "render/air_look.hpp"
#include "render/atmosphere.hpp"
#include "render/environment_map.hpp"

#include <optional>

namespace lcd {

/// What surfaces reflect: the sky and the ground around, without the sun itself
class Environment {
public:
    Environment(const Device& device, const Atmosphere& atmosphere);

    /// Makes the picture of the sky again. To be called before the first use, and outside rendering.
    /// @param physical the sky that the air's light makes, not the plain one
    void renew(VkCommandBuffer commands, const SkyMoment& moment, const SkyLight& light, bool physical);

    /// Everything around, blurrier with every level (a samplerCube): level 0 for a mirror, the last for a
    /// surface as rough as can be, which is also what light falls on a matt one
    VkDescriptorImageInfo surroundings() const { return surroundings_.reflected(); }
    /// By roughness and how squarely a surface is seen: how much of that it reflects (reflection_table.comp)
    VkDescriptorImageInfo reflectionTable() const;

private:
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSetLayout airLayout_;
    ComputePipeline makeSky_;
    ComputePipeline makeAir_;
    EnvironmentMap surroundings_;
    VkDescriptorSet sky_;
    VkDescriptorSet air_;
    ComputedImage table_;
};

} // namespace lcd
