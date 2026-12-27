#pragma once

#include "render/attachment.hpp"
#include "render/pipeline.hpp"
#include "render/road_marks.hpp"
#include "render/sampler.hpp"
#include "render/texture_image.hpp"
#include "render/wet_road.hpp"

#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// Where the cars of the past have driven, seen from above: red is the rubber they left along the racing
/// line. Green is how well the ground there holds water (sim/puddles). The web's createRacingLineMask.
struct RubberLine {
    Image picture;
    // In the world: the corner of the picture's first pixel, and its side (m)
    double x = 0.0;
    double z = 0.0;
    double side = 1.0;
};

/// What drawing a circuit's road needs besides its model
struct RoadPlan {
    RubberLine rubber;
    /// None for a circuit without a road to leave marks on
    std::optional<RoadTiles> tiles;
};

/// The road's rubber and marks on the card
class RoadSurface {
public:
    /// As in model.glsl
    struct Constants {
        /// The rubber line's corner along x and z, 1 over its side, and 1 if there are marks
        std::array<float, 4> rubber{};
        /// The first square's corner along x and z, squares for each metre, and metres for each pixel
        std::array<float, 4> squares{};
        /// How many squares along x and z, and 1 over the picture's size across and down
        std::array<float, 4> picture{};
        /// A square's pixels, and how strongly the racing line's rubber shows
        std::array<float, 4> square{};
    };

    /// @param plan not needed afterwards
    RoadSurface(const Device& device, const RoadPlan& plan, std::size_t framesInFlight);

    /// What the car did since the last frame, drawn into the marks. Outside vkCmdBeginRendering, before
    /// anything reads them.
    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param kept whether marks are left at all; those there go when not
    /// @param car none while nobody drives
    /// @param water on the road
    void advance(VkCommandBuffer commands, std::size_t frame, bool kept, double seconds,
                 const RoadMarks::Car* car, const WetRoad& water);
    /// @param rubber on the racing line, 0 to 1 (`Weather`)
    void setRubber(double rubber);
    /// RoadMarks::drying, if marks are left
    bool drying() const { return kept_ && laid_->drying(); }

    /// To read the rubber, the squares' index and the marks with
    std::array<VkDescriptorImageInfo, 3> descriptors() const;
    Constants constants() const;

private:
    std::array<float, 4> rubberPlace_;
    float strength_ = 1.0F;
    SmoothSampler smooth_;
    std::optional<TextureImage> rubber_;
    std::optional<TextureImage> index_;
    Attachment marks_;
    std::optional<Pipeline> stamp_;
    std::optional<Pipeline> fade_;
    std::vector<std::unique_ptr<Buffer>> vertices_;
    std::optional<RoadMarks> laid_;
    bool kept_ = false;
    /// Whether the marks' picture has been drawn once
    bool drawn_ = false;
};

} // namespace lcd
