#pragma once

#include "render/atmosphere.hpp"
#include "render/attachment.hpp"
#include "render/buffer.hpp"
#include "render/cloud_field.hpp"
#include "render/pipeline.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// The clouds in a frame
struct ShownClouds {
    CloudRecipe recipe;
    /// How far their pattern has gone since they were picked (repeats)
    std::array<double, 2> drifted{};
    /// Where the plain sky's flat clouds are, in seconds
    double clock = 0.0;
};

/// The clouds over the finished scene, and their shadows on it. In each frame one pixel out of 4 x 4 is
/// found (cloud_march.comp), and the others are what they were before, moved to where that is now.
class CloudView {
public:
    CloudView(const Device& device, const Atmosphere& atmosphere, std::size_t framesInFlight);

    /// The scene was made again, or they are drawn otherwise. The card must not be drawing.
    /// @param depths of the scene, with one sample for each pixel, for all shaders to read while this draws
    void read(const Attachment& depths, CloudDetail detail);

    /// What the frame shows. To be called once, before the rest.
    void prepare(std::size_t frame, const ShownClouds& clouds, const SkyMoment& moment, const Camera& camera);
    /// Whether there are any in the prepared frame; if not, the rest does nothing
    bool shown() const { return shown_.has_value(); }

    /// How much of them the sun shines through. Outside rendering, like all that follows.
    void drawFromSun(VkCommandBuffer commands) const;
    /// Their shadows on the scene, which fragment shaders may read before and after
    void drawShade(VkCommandBuffer commands, const Attachment& scene) const;
    /// And they themselves, over it
    void draw(VkCommandBuffer commands, const Attachment& scene) const;

private:
    /// As cloud_passes.glsl has them
    struct Eye {
        std::array<float, 4> right;
        std::array<float, 4> up;
        std::array<float, 4> back;
        std::array<float, 4> at;
    };
    struct Told;
    /// As cloud_over.frag has it
    struct Over {
        std::array<float, 4> right;
        std::array<float, 4> up;
        std::array<float, 4> back;
        std::array<float, 4> glow;
        float grey;
        float haze;
        float under;
    };
    struct Shown {
        std::size_t frame;
        /// Which of the pictures that are kept it makes; the other is the last frame's
        std::size_t kept;
        CloudMaps maps;
        Eye eye;
        Over over;
        float shade;
    };

    VkDescriptorSet set() const { return sets_[shown_->frame * 2 + shown_->kept]; }
    void lay(VkCommandBuffer commands, const Attachment& scene, const Pipeline& pipeline, VkDescriptorSet set,
             std::span<const std::byte> constants) const;

    SmoothSampler smooth_;
    SmoothSampler tiled_;
    /// What they are made of, and chance
    std::array<std::unique_ptr<TableImage>, 4> tables_;
    std::vector<std::unique_ptr<Buffer>> told_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSetLayout overLayout_;
    /// For each frame in flight, and each of the two pictures it may make
    std::vector<VkDescriptorSet> sets_;
    std::array<VkDescriptorSet, 2> overSets_{};
    // The maps from the sun, one under the other
    Attachment mapsFound_;
    std::array<Attachment, 2> maps_;
    Attachment found_;
    Attachment foundFar_;
    std::array<Attachment, 2> clouds_;
    ComputePipeline fromSun_;
    ComputePipeline settleMaps_;
    ComputePipeline march_;
    ComputePipeline settle_;
    Pipeline shade_;
    Pipeline over_;
    CloudDetail detail_ = CloudDetail::None;
    std::optional<Shown> shown_;
    /// The last one that was shown, if the frame before this one had clouds
    std::optional<Shown> before_;
    std::uint32_t count_ = 0;
    /// The pictures were made again, and hold nothing yet
    mutable bool fresh_ = true;
};

} // namespace lcd
