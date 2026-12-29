#pragma once

#include "content/player_settings.hpp"
#include "hud/gt_like.hpp"
#include "render/pit_marks_look.hpp"
#include "render/racing_line_look.hpp"
#include "sim/drive_state.hpp"
#include "sim/live_guide.hpp"

#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// The racing line, the lines along the road's edges and the way into the pit box while the player drives, as
/// the settings have them, and the box.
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
    /// @param corner `corner` is wanted, the line shown or not
    void advance(double seconds, const DriveState& state, const PlayerSettings& settings,
                 bool corner = false);
    /// Nothing is driven
    void hide();

    /// What the lap asks of the car where it is
    const hud::CornerCall& corner() const { return corner_; }
    std::span<const LinePiece> line() const { return line_; }
    std::span<const LinePiece> pits() const { return pits_; }
    std::span<const LinePiece> edges() const { return edges_; }

private:
    void showPits(double seconds, const DriveState& state, bool guided);

    const Track* track_ = nullptr;
    Ground* ground_ = nullptr;
    std::optional<CarGuides> guides_;
    LiveGuide live_;
    std::optional<LineMarks> lineMarks_;
    std::optional<EdgeMarks> edgeMarks_;
    std::optional<PitLane> lane_;
    /// Which box they are of
    std::optional<std::size_t> box_;
    std::optional<PitBoxMarks> boxMarks_;
    /// Laid when it is first wanted
    std::vector<LinePiece> way_;
    double seconds_ = 0.0;
    hud::CornerCall corner_;
    std::vector<LinePiece> line_;
    std::vector<LinePiece> pits_;
    std::vector<LinePiece> edges_;
};

} // namespace lcd
