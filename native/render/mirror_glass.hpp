#pragma once

#include "content/car_mirrors.hpp"
#include "render/buffer.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/rear_view.hpp"
#include "render/sampler.hpp"

#include <optional>
#include <vector>

namespace lcd {

/// The glass of a car's own mirrors (content/car_mirrors), which shows what is behind the car
class MirrorGlass {
public:
    /// @param mirrors live ones; not needed afterwards
    MirrorGlass(const Device& device, const CarMirrors& mirrors, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// What it reflects, to be drawn with camera()
    const RearView& behind() const { return behind_; }
    /// @param body from the car's model to the world
    RearCamera camera(const Mat4& body) const;

    /// Between vkCmdBeginRendering and vkCmdEndRendering of the scene, among what is solid
    /// @param toPicture from the world to the scene's clip space
    void draw(VkCommandBuffer commands, const Mat4& toPicture, const Mat4& body) const;

private:
    const Device& device_;
    RearWindow window_;
    std::array<float, 3> eye_;
    std::vector<CarMirrors::Sheet> sheets_;
    std::optional<Buffer> corners_;
    RearView behind_;
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet set_;
    std::optional<Pipeline> pipeline_;
};

} // namespace lcd
