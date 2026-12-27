#pragma once

#include "render/air_look.hpp"
#include "render/atmosphere.hpp"
#include "render/attachment.hpp"
#include "render/camera.hpp"
#include "render/pipeline.hpp"

namespace lcd {

/// The air between the eye and far things, over the finished scene
class AirHaze {
public:
    AirHaze(const Device& device, const Atmosphere& atmosphere);

    /// @param depths of the scene, of one sample; the card must not be drawing
    void read(const Attachment& depths);
    /// Outside vkCmdBeginRendering; `scene` and the depths are for fragment shaders to read, before and after
    void draw(VkCommandBuffer commands, const Attachment& scene, const Camera& camera,
              const HazeLook& look) const;

private:
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_;
    VkDescriptorSet set_;
    Pipeline pipeline_;
};

} // namespace lcd
