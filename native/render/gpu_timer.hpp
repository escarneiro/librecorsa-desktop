#pragma once

#include "render/device.hpp"

#include <optional>

namespace lcd {

/// Measures how long the card works on one frame's commands. One for each frame in flight.
class GpuTimer {
public:
    explicit GpuTimer(const Device& device);
    ~GpuTimer();
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    /// Around the commands to measure, outside vkCmdBeginRendering
    void begin(VkCommandBuffer commands);
    void end(VkCommandBuffer commands);

    /// The time of the commands last measured, once the card has finished them. Nothing before the first, or
    /// when this card can't measure.
    std::optional<double> milliseconds() const;

private:
    const Device& device_;
    VkQueryPool queries_ = VK_NULL_HANDLE;
    /// The bits of a timestamp that count; 0 when the card can't measure
    std::uint64_t mask_ = 0;
    double nanosecondsPerTick_ = 0.0;
    bool used_ = false;
};

} // namespace lcd
