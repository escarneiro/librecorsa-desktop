#pragma once

#include "content/car_fumes.hpp"
#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/pipeline.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace lcd {

/// Draws the flames and the sparks of a car's exhausts and brakes (CarFumes), into the scene and into the
/// mirrors. Their smoke and dust are drawn as the tyres' are, by Particles.
class Fumes {
public:
    Fumes(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// Those of this frame
    /// @param frame which of the frames in flight this is; the card has finished its last one
    /// @param fumes none for none
    /// @param body from the car's model to the world
    void prepare(std::size_t frame, const CarFumes* fumes, const Mat4& body);
    /// Over all that is solid or glass. Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport
    /// and scissor set
    void draw(VkCommandBuffer commands, bool mirror, const Camera& camera, float aspect) const;

private:
    enum class Shape { Flame, Core, Spark };
    static constexpr std::size_t kShapes = 3;
    struct Range {
        std::uint32_t first = 0;
        std::uint32_t count = 0;
    };
    void make(std::optional<Pipeline>& pipeline, VkSampleCountFlagBits samples) const;

    const Device& device_;
    std::optional<Pipeline> scene_;
    std::optional<Pipeline> mirror_;
    std::unique_ptr<Buffer> shapes_;
    std::array<Range, kShapes> corners_{};
    std::vector<std::unique_ptr<Buffer>> frames_;
    // Of this frame
    std::size_t frame_ = 0;
    std::array<Range, kShapes> seen_{};
    Mat4 body_{};
};

} // namespace lcd
