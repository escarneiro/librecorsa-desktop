#pragma once

#include "render/device.hpp"

namespace lcd {

/// Reads an image between its texels too
class SmoothSampler {
public:
    enum class Past {
        /// Past its edges is what is at them; and only its first level is read
        Edges,
        /// Past them it starts again, on every level, and between them
        Again
    };
    explicit SmoothSampler(const Device& device, Past past = Past::Edges);
    ~SmoothSampler() { vkDestroySampler(device_.handle(), sampler_, nullptr); }
    SmoothSampler(const SmoothSampler&) = delete;
    SmoothSampler& operator=(const SmoothSampler&) = delete;

    VkSampler handle() const { return sampler_; }

private:
    const Device& device_;
    VkSampler sampler_ = VK_NULL_HANDLE;
};

} // namespace lcd
