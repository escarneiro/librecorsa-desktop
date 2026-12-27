#pragma once

#include "render/attachment.hpp"
#include "render/buffer.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/sampler.hpp"

#include <array>
#include <memory>
#include <span>
#include <vector>

namespace lcd {

/// A part of the interface that shows the scene blurred behind it: the web's frosted glass
/// (`backdrop-filter: blur`). The interface draws its own tint and edges over it.
struct GlassPane {
    /// In the window's pixels: left, top, right, bottom
    std::array<float, 4> rect{};
    /// What of it can be seen, the same way: a pane scrolled partly out of its list is cut off
    std::array<float, 4> clip{};
    /// Of its corners, in pixels
    float radius = 0.0F;
    /// 0 shows the scene as it is, 1 all blurred
    float opacity = 1.0F;
};

/// Blurs the scene for the panes of glass, and gives the window's pass what it needs to show them
class Glass {
public:
    /// More are left out
    static constexpr std::size_t kMostPanes = 16;

    Glass(const Device& device, std::size_t framesInFlight);
    Glass(const Glass&) = delete;
    Glass& operator=(const Glass&) = delete;

    /// The scene's picture (tone_map.hpp) was made again, at this size. The card must not be drawing.
    /// @param graded in kShaderRead's layout while it is read
    void read(const Attachment& graded);
    /// For the frame about to be recorded, whose earlier use the card has finished
    /// @param blur standard deviation of the blur, in the scene's pixels
    void prepare(std::size_t frame, std::span<const GlassPane> panes, float blur);
    /// After the scene's picture is drawn and before the window's pass, outside any rendering
    void draw(VkCommandBuffer commands, std::size_t frame);

    /// Set 1 of the window's pass (picture.hpp): the blurred scene and the panes
    VkDescriptorSetLayout pictureLayout() const { return pictureLayout_; }
    VkDescriptorSet pictureSet(std::size_t frame) const { return pictureSets_[frame]; }

private:
    void pass(VkCommandBuffer commands, const Pipeline& pipeline, VkDescriptorSet source,
              const Attachment& target, std::span<const std::byte> constants) const;

    const Device& device_;
    /// The scene a quarter of its size: `blurred_` is what the picture reads; `across_` is blurred one way
    /// only
    Attachment blurred_;
    Attachment across_;
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout sourceLayout_;
    VkDescriptorSetLayout pictureLayout_;
    VkDescriptorSet fromPicture_;
    VkDescriptorSet fromBlurred_;
    VkDescriptorSet fromAcross_;
    std::vector<VkDescriptorSet> pictureSets_;
    std::vector<std::unique_ptr<Buffer>> panes_;
    std::vector<std::size_t> paneCount_;
    std::vector<float> blur_;
    Pipeline down_;
    Pipeline blurPass_;
    /// Whether `blurred_` has been put in the layout the picture reads, since it was made
    bool ready_ = false;
};

} // namespace lcd
