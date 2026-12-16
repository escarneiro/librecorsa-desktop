#pragma once

#include "render/vulkan.hpp"

/// How far away each pixel is. Reversed: 1 is near and 0 far away, which spreads a float's precision evenly
/// over the kilometres of a circuit. So it is cleared to 0, and what is nearer is greater.
/// What is exactly as near as what is there covers it, as in the web version.
namespace lcd::depth {

constexpr VkFormat kFormat = VK_FORMAT_D32_SFLOAT;
constexpr float kFarthest = 0.0F;
constexpr VkCompareOp kNearer = VK_COMPARE_OP_GREATER_OR_EQUAL;

} // namespace lcd::depth
