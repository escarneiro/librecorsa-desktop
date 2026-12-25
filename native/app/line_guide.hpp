#pragma once

#include "content/player_settings.hpp"
#include "render/racing_line_look.hpp"
#include "sim/drive_state.hpp"
#include "sim/live_guide.hpp"

#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// The racing line and the lines along the road's edges while the player drives, as the settings have them.
/// What they need is worked out when they are first shown.
class LineGuide {
public:
    /// Another car or circuit
    /// @param track, ground (may be none) have to live until the next call
    void setContent(const CarData& car, const Track& track, Ground* ground);
    /// No car or circuit
    void clear();

    /// The car's next picture
    /// @param seconds since the last one, 0 in a pause
    void advance(double seconds, const DriveState& state, const PlayerSettings& settings);
    /// Nothing is driven
    void hide();

    std::span<const LinePiece> line() const { return line_; }
    std::span<const LinePiece> edges() const { return edges_; }

private:
    const Track* track_ = nullptr;
    Ground* ground_ = nullptr;
    std::optional<CarGuides> guides_;
    LiveGuide live_;
    std::optional<LineMarks> lineMarks_;
    std::optional<EdgeMarks> edgeMarks_;
    std::vector<LinePiece> line_;
    std::vector<LinePiece> edges_;
};

} // namespace lcd
