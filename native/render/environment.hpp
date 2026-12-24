#pragma once

#include "render/daylight.hpp"
#include "render/environment_map.hpp"

namespace lcd {

/// What surfaces reflect: the sky and the ground around, without the sun itself
class Environment {
public:
    Environment(const Device& device, const Daylight& daylight);

    /// Everything around, blurrier with every level (a samplerCube): level 0 for a mirror, the last for a
    /// surface as rough as can be, which is also what light falls on a matt one
    VkDescriptorImageInfo surroundings() const { return surroundings_.reflected(); }
    /// By roughness and how squarely a surface is seen: how much of that it reflects (reflection_table.comp)
    VkDescriptorImageInfo reflectionTable() const;

private:
    EnvironmentMap surroundings_;
    ComputedImage table_;
};

} // namespace lcd
