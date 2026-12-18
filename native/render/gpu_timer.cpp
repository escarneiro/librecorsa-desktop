#include "render/gpu_timer.hpp"

#include <array>

namespace lcd {

GpuTimer::GpuTimer(const Device& device) : device_(device) {
    const auto families =
        listOf<VkQueueFamilyProperties>([&](std::uint32_t* count, VkQueueFamilyProperties* out) {
            vkGetPhysicalDeviceQueueFamilyProperties(device_.physical(), count, out);
        });
    const std::uint32_t bits = families[device_.queueFamily()].timestampValidBits;
    if (bits == 0)
        return;
    mask_ = bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(device_.physical(), &properties);
    nanosecondsPerTick_ = static_cast<double>(properties.limits.timestampPeriod);

    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = 2;
    check(vkCreateQueryPool(device_.handle(), &info, nullptr, &queries_), "vkCreateQueryPool");
}

GpuTimer::~GpuTimer() {
    vkDestroyQueryPool(device_.handle(), queries_, nullptr);
}

void GpuTimer::begin(VkCommandBuffer commands) {
    if (mask_ == 0)
        return;
    vkCmdResetQueryPool(commands, queries_, 0, 2);
    vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, queries_, 0);
}

void GpuTimer::end(VkCommandBuffer commands) {
    if (mask_ == 0)
        return;
    vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queries_, 1);
    used_ = true;
}

std::optional<double> GpuTimer::milliseconds() const {
    if (!used_)
        return std::nullopt;
    std::array<std::uint64_t, 2> ticks{};
    const VkResult result = vkGetQueryPoolResults(device_.handle(), queries_, 0, 2, sizeof ticks,
                                                  ticks.data(), sizeof ticks[0], VK_QUERY_RESULT_64_BIT);
    check(result, "vkGetQueryPoolResults");
    if (result == VK_NOT_READY)
        return std::nullopt;
    // Masked, so that a counter that wrapped around in between still gives the difference
    return static_cast<double>((ticks[1] - ticks[0]) & mask_) * nanosecondsPerTick_ / 1e6;
}

} // namespace lcd
