#pragma once

#include "render/attachment.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/sampler.hpp"

#include <memory>
#include <vector>

namespace lcd {

/// The glow round bright things: what is brighter than white, blurred ever wider in ever smaller copies,
/// which are then blended on the way back up (the mipmap blur of the postprocessing library's BloomEffect, as
/// the web sets it)
class Bloom {
public:
    explicit Bloom(const Device& device);

    /// The scene was made again. The card must not be drawing.
    /// @param scene in kShaderRead's layout while it is drawn
    void read(const Attachment& scene);
    /// @param from how bright a pixel has to be to glow
    void draw(VkCommandBuffer commands, float from) const;
    /// Half the scene's size, in kShaderRead's layout once drawn
    VkImageView view() const { return up_.front()->view(); }

private:
    const Device& device_;
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    /// What reads each picture, in the order they are drawn
    std::vector<VkDescriptorSet> sets_;
    Attachment bright_;
    std::vector<std::unique_ptr<Attachment>> down_;
    /// One fewer: the smallest is only made once
    std::vector<std::unique_ptr<Attachment>> up_;
    Pipeline select_;
    Pipeline shrink_;
    Pipeline grow_;
};

} // namespace lcd
