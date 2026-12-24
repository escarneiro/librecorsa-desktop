#pragma once

#include "render/vulkan.hpp"

namespace lcd {

/// What the scene is drawn to, before tone_map.hpp makes it fit for a screen: light of any brightness
constexpr VkFormat kSceneFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
/// Places in each pixel where edges are looked for, which smooths them. Every card has 4.
constexpr VkSampleCountFlagBits sceneSamples(bool several) {
    return several ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
}

} // namespace lcd
