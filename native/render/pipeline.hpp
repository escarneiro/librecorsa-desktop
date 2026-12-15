#pragma once

#include "render/device.hpp"

#include <cstdint>
#include <span>

namespace lcd {

struct PipelineOptions {
    /// SPIR-V, from lcd_add_shaders
    std::span<const std::uint32_t> vertex;
    std::span<const std::uint32_t> fragment;
    VkFormat colourFormat = VK_FORMAT_UNDEFINED;
    /// Tests and writes depth (depth.hpp). Without it, what is drawn covers all before it.
    bool depth = false;
    /// Blends colours that were already multiplied by their alpha, rather than replacing what is there
    bool blend = false;
    /// Size of the vertex shader's push constants
    std::uint32_t pushConstantBytes = 0;
    VkDescriptorSetLayout descriptors = VK_NULL_HANDLE;
};

/// How to draw one kind of thing: shaders and fixed settings. Triangles without vertex buffers, for now.
class Pipeline {
public:
    Pipeline(const Device& device, const PipelineOptions& options);
    ~Pipeline();
    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;

    VkPipelineLayout layout() const { return layout_; }
    void bind(VkCommandBuffer commands) const {
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    }

private:
    const Device& device_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace lcd
