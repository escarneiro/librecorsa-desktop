#pragma once

#include "render/device.hpp"

namespace lcd {

/// Reads an image between its texels too, and past its edges what is at them
class SmoothSampler {
public:
    explicit SmoothSampler(const Device& device);
    ~SmoothSampler() { vkDestroySampler(device_.handle(), sampler_, nullptr); }
    SmoothSampler(const SmoothSampler&) = delete;
    SmoothSampler& operator=(const SmoothSampler&) = delete;

    VkSampler handle() const { return sampler_; }

private:
    const Device& device_;
    VkSampler sampler_ = VK_NULL_HANDLE;
};

} // namespace lcd
