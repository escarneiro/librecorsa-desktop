#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace lcd {

/// The Vulkan version the renderer is written for: dynamic rendering and synchronization2 are part of it
constexpr std::uint32_t kVulkanVersion = VK_API_VERSION_1_3;

/// @throws std::runtime_error naming the call and the result, when it is an error (not for VK_SUBOPTIMAL_KHR
/// and the like)
void check(VkResult result, const char* call);

/// Vulkan's "ask for the count, then for the items"
template <class T, class Query> std::vector<T> listOf(Query query) {
    std::uint32_t count = 0;
    query(&count, nullptr);
    std::vector<T> items(count);
    query(&count, items.data());
    items.resize(count);
    return items;
}

} // namespace lcd
