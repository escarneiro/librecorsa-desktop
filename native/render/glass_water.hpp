#pragma once

#include "content/windscreen.hpp"
#include "render/attachment.hpp"
#include "render/buffer.hpp"
#include "render/descriptors.hpp"
#include "render/pipeline.hpp"
#include "render/sampler.hpp"
#include "render/windscreen_look.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// Draws the water on the glass before the driver (WindscreenWater): first how high it stands on the glass
/// (the water map), and then the glass over the finished scene, which each drop shows turned round.
class GlassWater {
public:
    GlassWater(const Device& device, std::size_t framesInFlight);

    /// Another car's; not needed afterwards. The card must not be drawing. Unchanged if this throws.
    void setGlass(const CarGlass& glass, bool ownWipers);
    /// The card must not be drawing.
    void setDetail(GlassWaterDetail detail);
    /// Of what it is drawn over; the card must not be drawing
    void read(const Attachment& scene);

    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param water null or dry for a frame without
    /// @param body, light as in glassWaterLook()
    void prepare(std::size_t frame, const WindscreenWater* water, const Mat4& body, const Camera& camera,
                 double light);
    /// Whether there is any in this frame
    bool shown() const { return on_ != WindscreenWater::On::Nothing; }

    /// The rest outside vkCmdBeginRendering, and only if shown(). The water map, where it changed:
    void drawMap(VkCommandBuffer commands);
    /// The glass, over a finished scene of one sample that shaders read before and after
    /// @param depths the scene's, the same
    void draw(VkCommandBuffer commands, const Attachment& scene, const Attachment& depths) const;

private:
    using On = WindscreenWater::On;
    /// Height and slope, and which height is the highest
    struct Map {
        Map(const Device& device, VkExtent2D size);
        Attachment water;
        Attachment depths;
    };
    struct Frame {
        std::unique_ptr<Buffer> look;
        std::unique_ptr<Buffer> drops;
        std::unique_ptr<Buffer> film;
        /// For the beads, and for the glass and the visor
        VkDescriptorSet beads = VK_NULL_HANDLE;
        VkDescriptorSet glass = VK_NULL_HANDLE;
        VkDescriptorSet visor = VK_NULL_HANDLE;
    };
    /// As glass_drop.vert and glass_beads.frag have it
    struct MapLook {
        std::array<float, 2> extent;
        float largest;
        float soft;
        std::array<std::uint32_t, 2> patches;
    };

    Map& map() { return on_ == On::Visor ? visorMap_ : windscreenMap_; }
    void readMaps() const;

    const Device& device_;
    SmoothSampler sampler_;
    Descriptors descriptors_;
    VkDescriptorSetLayout beadsLayout_;
    VkDescriptorSetLayout glassLayout_;
    VkDescriptorSetLayout copyLayout_;
    VkDescriptorSet copySet_;
    std::vector<Frame> frames_;
    GlassWaterDetail detail_ = GlassWaterDetail::High;
    Map windscreenMap_;
    Map visorMap_;
    /// The scene, smaller
    Attachment copy_;
    Pipeline drops_;
    Pipeline beads_;
    Pipeline windscreen_;
    Pipeline sides_;
    Pipeline visor_;
    Pipeline copying_;
    VkExtent2D scene_{};

    std::optional<Windscreen> glass_;
    bool ownWipers_ = false;
    std::vector<CarGlass::Sheet> sheets_;
    std::unique_ptr<Buffer> corners_;

    // Of this frame
    std::size_t frame_ = 0;
    On on_ = On::Nothing;
    bool wetSides_ = false;
    std::uint32_t dropCount_ = 0;
    bool hasBeads_ = false;
    MapLook mapLook_{};
    /// Whose water the map shows
    On mapped_ = On::Nothing;
    bool mapDue_ = false;
};

} // namespace lcd
