#pragma once

#include "render/device.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace lcd {

struct PipelineOptions {
    /// SPIR-V, from lcd_add_shaders
    std::span<const std::uint32_t> vertex;
    /// Empty to draw nothing but depth, where nothing can be seen through
    std::span<const std::uint32_t> fragment;
    /// The fragment shader's constants 0, 1 and so on (specialization constants), such as whether to build a
    /// part of it in; true unless given
    std::span<const VkBool32> choices;
    /// VK_FORMAT_UNDEFINED to draw to an image of depths alone
    VkFormat colourFormat = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    /// Whether there is a depth image (depth.hpp) beside the colours, used or not
    bool hasDepth = true;
    /// Size of a vertex in the vertex buffer, and what is in it. 0 for shaders that make their own.
    std::uint32_t vertexBytes = 0;
    /// Of what is the same for all of an instance's vertices, in a buffer of its own; 0 for none
    std::uint32_t instanceBytes = 0;
    /// Bound as Pipeline::kVertices and Pipeline::kInstances
    std::span<const VkVertexInputAttributeDescription> vertexAttributes;
    /// Each vertex after the first two makes a triangle with those before it, rather than three each their
    /// own
    bool strip = false;
    /// Leaves out what is behind what was drawn before (depth.hpp)
    bool depthTest = false;
    /// Hides what is drawn later and lies behind
    bool depthWrite = false;
    /// The depth bias and depth writing are set while drawing (vkCmdSetDepthBiasEnable, vkCmdSetDepthBias,
    /// vkCmdSetDepthWriteEnable), and depthWrite is only where they start
    bool depthSetWhileDrawing = false;
    /// Each pixel's alpha says how many of its samples are covered
    bool alphaToCoverage = false;
    enum class Blend {
        /// Replaces what is there
        None,
        /// Colours that were already multiplied by their alpha are laid over it
        Over,
        /// Added to it, or taken away from it, alpha as well
        Add,
        Subtract,
        /// Added to what is there, once that is multiplied by the shader's second colour
        /// (Device::blendsThrough)
        Through
    };
    Blend blend = Blend::None;
    std::uint32_t pushConstantBytes = 0;
    VkShaderStageFlags pushConstantStages = VK_SHADER_STAGE_VERTEX_BIT;
    /// For set 0, 1 and so on
    std::span<const VkDescriptorSetLayout> descriptors;
};

/// How to draw one kind of thing: shaders and fixed settings. With vertex buffers, vkCmdSetCullMode and
/// vkCmdSetFrontFace have to be called before drawing; without, both sides of a triangle are drawn.
class Pipeline {
public:
    using Blend = PipelineOptions::Blend;
    // Where the buffers are bound
    static constexpr std::uint32_t kVertices = 0;
    static constexpr std::uint32_t kInstances = 1;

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

/// A compute shader with one set of descriptors
class ComputePipeline {
public:
    /// @param shader SPIR-V, from lcd_add_shaders
    ComputePipeline(const Device& device, std::span<const std::uint32_t> shader,
                    VkDescriptorSetLayout descriptors, std::uint32_t pushConstantBytes);
    ~ComputePipeline();
    ComputePipeline(const ComputePipeline&) = delete;
    ComputePipeline& operator=(const ComputePipeline&) = delete;

    /// @param constants as many bytes as it was made for
    /// @param groups how many groups of pixels to make, across and down
    void run(VkCommandBuffer commands, VkDescriptorSet descriptors, std::span<const std::byte> constants,
             std::uint32_t groups) const {
        run(commands, descriptors, constants, {groups, groups});
    }
    void run(VkCommandBuffer commands, VkDescriptorSet descriptors, std::span<const std::byte> constants,
             VkExtent2D groups) const;

private:
    const Device& device_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace lcd
