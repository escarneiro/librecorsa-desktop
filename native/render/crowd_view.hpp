#pragma once

#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/crowd_look.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

class Upload;

/// Draws a circuit's people. Only into the scene: they throw no shadow, and mirrors and reflections go
/// without them, as in the web.
class CrowdView {
public:
    /// @param frameLayout ModelView::frameLayout()
    CrowdView(const Device& device, const Crowd& crowd, std::size_t framesInFlight,
              VkSampleCountFlagBits samples, VkDescriptorSetLayout frameLayout);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples, VkDescriptorSetLayout frameLayout);

    struct Shown {
        /// Since the last frame; 0 stops them
        double seconds = 0.0;
        CrowdDetail detail = CrowdDetail::High;
        /// Of the car they look at
        std::array<double, 3> car{};
        /// How much of the night it is, for cameras to flash; 0 for none
        double flashes = 0.0;
    };
    /// @param frame which of the frames in flight this is; the card has finished its last one
    void prepare(std::size_t frame, const Shown& shown, const Camera& camera);
    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set
    /// @param scene ModelView::frameSet() for the scene
    void draw(VkCommandBuffer commands, VkDescriptorSet scene) const;

    /// People in the last frame
    std::size_t shown() const { return shown_; }

private:
    struct Frame {
        std::unique_ptr<Buffer> constants;
        std::unique_ptr<Buffer> people;
        VkDescriptorSet set = VK_NULL_HANDLE;
        /// Of `picks_`
        std::uint64_t holds = 0;
    };

    const Device& device_;
    CrowdPick pick_;
    Descriptors descriptors_;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    std::unique_ptr<Buffer> corners_;
    std::unique_ptr<Buffer> indices_;
    std::uint32_t indexCount_ = 0;
    std::vector<Frame> frames_;
    std::optional<Pipeline> pipeline_;
    double clock_ = 0.0;
    std::uint64_t picks_ = 0;
    // Of this frame
    std::size_t frame_ = 0;
    std::uint32_t shown_ = 0;
};

} // namespace lcd
