#pragma once

#include "render/barrier.hpp"
#include "render/computed_image.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"

#include <optional>
#include <vector>

namespace lcd {

/// Everything around a place, as surfaces there reflect it: a sharp picture that somebody makes, and from it
/// one that is blurrier with every level
class EnvironmentMap {
public:
    /// How the sharp picture is used while it is made: written by compute shaders, or drawn to a side at a
    /// time
    enum class MadeBy { Computing, Drawing };
    EnvironmentMap(const Device& device, MadeBy by);

    /// Only its first level needs making. Always in VK_IMAGE_LAYOUT_GENERAL
    const ComputedImage& sharp() const { return sharp_; }
    /// Before the first is made, and before any that is computed
    void begin(VkCommandBuffer commands) const;
    /// Before and after a side of the sharp picture is drawn, between vkCmdBeginRendering and
    /// vkCmdEndRendering
    void beginSide(VkCommandBuffer commands, std::uint32_t side) const;
    void endSide(VkCommandBuffer commands, std::uint32_t side) const;
    /// Once the sharp picture is made
    void blur(VkCommandBuffer commands);

    /// A samplerCube: level 0 for a mirror, the last for a surface as rough as can be, which is also what
    /// light falls on a matt one. There from the first blur() on.
    VkDescriptorImageInfo reflected() const { return blurred_.reading(kShaderRead.layout); }

private:
    MadeBy by_;
    ComputedImage sharp_;
    ComputedImage blurred_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    ComputePipeline filter_;
    /// Only for a sharp picture that is drawn: pixels may be broken there
    std::optional<ComputePipeline> mend_;
    VkDescriptorSet mendSet_ = VK_NULL_HANDLE;
    /// For each level
    std::vector<VkDescriptorSet> sets_;
    bool blurredBefore_ = false;
};

} // namespace lcd
