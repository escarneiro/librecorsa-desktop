#pragma once

#include "render/buffer.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/spray_look.hpp"
#include "render/texture_image.hpp"
#include "sim/tyre_spray.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// Draws the water that tyres throw up (TyreSpray). Only into the scene, as the falling rain.
class Spray {
public:
    Spray(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// @param frame which of the frames in flight this is; the card has finished its last one
    void prepare(std::size_t frame, std::span<const SeenSpray> puffs, const SprayFrame& look);
    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set, over all that is
    /// solid or glass
    void draw(VkCommandBuffer commands) const;

private:
    struct Frame {
        std::unique_ptr<Buffer> constants;
        std::unique_ptr<Buffer> puffs;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };

    const Device& device_;
    Descriptors descriptors_;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    std::unique_ptr<TextureImage> wisps_;
    std::vector<Frame> frames_;
    std::optional<Pipeline> pipeline_;
    // Of this frame
    std::size_t frame_ = 0;
    std::uint32_t puffs_ = 0;
};

} // namespace lcd
