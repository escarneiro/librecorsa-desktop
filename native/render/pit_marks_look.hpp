#pragma once

#include "render/racing_line_look.hpp"
#include "sim/pit_guide.hpp"
#include "sim/pit_stop.hpp"

#include <array>
#include <vector>

/// What is painted in the pit lane for the player: the way into the box, and the box with its lollipop (the web's
/// `pit-guide-visual.ts` and `pit-box-visual.ts`)
namespace lcd {

/// Dashes along the way, and chevrons into the box; to be laid over the racing line
/// @param ground the circuit's model's; none for the road the samples describe
std::vector<LinePiece> pitGuidePieces(const PitGuide& way, Ground* ground);

/// The painted bay with its stop line, and the sign held out before it. Amber on the way in, green to stop, red
/// while the crew works, green again to go.
///
/// Otherwise than in the web the sign has only its own light, and neither it nor the paint shows in the mirrors.
class PitBoxMarks {
public:
    /// @param ground it lies on the slope of; none for the lane's own height
    PitBoxMarks(const PitBox& box, Ground* ground);

    /// Those to draw, after what `out` has
    /// @param seconds any clock's, for its pulse
    void add(std::vector<LinePiece>& out, const PitReading& pit, double seconds) const;

private:
    using Corners = std::array<std::array<float, 3>, 4>;

    Corners fill_{};
    std::array<Corners, 4> paint_{};
    std::vector<Corners> pole_;
    std::vector<Corners> sign_;
};

} // namespace lcd
