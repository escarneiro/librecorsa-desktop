#pragma once

#include "render/buffer.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/rain_look.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// Draws the rain that falls around the camera, and the headlights' beams that show in it. Only into the
/// scene: the mirrors and what the car reflects have none, as in the web.
class FallingRain {
public:
    FallingRain(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    struct Shown {
        RainScene scene;
        /// Of streaks, in the heaviest rain (GraphicsPlan)
        double most = 0.0;
        /// Of cars whose beams show
        std::size_t beamCars = 0;
    };
    /// To be called in every frame
    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param seconds since the last frame
    void prepare(std::size_t frame, double seconds, const Shown& shown, const Camera& camera,
                 VkExtent2D size);
    // Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set, over all else
    /// @param haze its strength for each metre (Daylight::haze)
    void drawBeams(VkCommandBuffer commands, const Camera& camera, float aspect, float haze) const;
    void drawStreaks(VkCommandBuffer commands) const;

private:
    struct Frame {
        std::unique_ptr<Buffer> constants;
        std::unique_ptr<Buffer> cones;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };

    const Device& device_;
    RainLook look_;
    Descriptors descriptors_;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    Buffer seeds_;
    std::vector<Frame> frames_;
    std::optional<Pipeline> streaksDrawn_;
    std::optional<Pipeline> conesDrawn_;
    // Of this frame
    std::size_t frame_ = 0;
    std::uint32_t streaks_ = 0;
    std::uint32_t cones_ = 0;
};

} // namespace lcd
