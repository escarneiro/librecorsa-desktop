#pragma once

#include "render/buffer.hpp"
#include "render/camera.hpp"
#include "render/pipeline.hpp"
#include "render/racing_line_look.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// Draws the racing line, the lines along the road's edges (LineMarks, EdgeMarks) and what is painted in the pit
/// lane (pit_marks_look.hpp). Only into the scene,
/// not in mirrors or reflections.
class RacingLineView {
public:
    RacingLineView(const Device& device, std::size_t framesInFlight, VkSampleCountFlagBits samples);
    /// Of the scene it is drawn to. The card must not be drawing.
    void setSamples(VkSampleCountFlagBits samples);

    /// @param frame which of the frames in flight this is; the card has finished its last one
    void prepare(std::size_t frame, std::span<const LinePiece> line, std::span<const LinePiece> pits,
                 std::span<const LinePiece> edges);
    /// Between vkCmdBeginRendering and vkCmdEndRendering, with the viewport and scissor set, over the road
    /// @param opacity the line's
    /// @param haze Daylight::haze
    void draw(VkCommandBuffer commands, const Camera& camera, float aspect, float opacity,
              const std::array<float, 4>& haze) const;

    /// Pieces in the last frame
    std::size_t shown() const { return std::size_t{line_} + pits_ + edges_; }

private:
    struct Frame {
        /// Grows with what it has to hold; the line's, the pits', then the edges'
        std::unique_ptr<Buffer> pieces;
        std::size_t room = 0;
    };

    const Device& device_;
    std::vector<Frame> frames_;
    std::optional<Pipeline> over_;
    std::optional<Pipeline> added_;
    // Of this frame
    std::size_t frame_ = 0;
    std::uint32_t line_ = 0;
    std::uint32_t pits_ = 0;
    std::uint32_t edges_ = 0;
};

} // namespace lcd
