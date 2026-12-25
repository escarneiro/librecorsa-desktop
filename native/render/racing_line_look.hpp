#pragma once

#include "content/player_settings.hpp"
#include "sim/ground.hpp"
#include "sim/live_guide.hpp"
#include "sim/pit_lane.hpp"
#include "sim/track.hpp"

#include <array>
#include <cstddef>
#include <vector>

/// What is drawn on the road to help the player: the racing line, in the colours of its braking, and the
/// road's edges (the web's `racing-line-style.ts`, `racing-line-visual.ts` and `track-edge-visual.ts`).
///
/// Otherwise than in the web, marks that were passed go back to the colours of the guide's zones: its keep
/// those of a moment ago until the line is painted anew.
namespace lcd {

/// As the player sets it (Settings, Driving, Assists)
struct LineStyle {
    /// All of the line, or where to lift and brake
    enum class Shows { Full, Zones };
    enum class Length { Short, Medium, Long, Lap };
    /// Green, amber and red, or one colour that is brighter where to brake
    enum class Colour { Braking, Single };
    enum class Shape { Dashes, Chevrons, Ribbon };
    enum class Warning { Early, Normal, Late };
    enum class EdgeColour { White, Braking };

    Shows shows = Shows::Full;
    /// The braking points follow the car's grip (LiveGuide)
    bool followsGrip = true;
    Length length = Length::Lap;
    double opacity = 0.88;
    Colour colour = Colour::Braking;
    Shape shape = Shape::Dashes;
    Warning warning = Warning::Normal;
    /// Thin lines along the road's edges, just ahead of the car
    bool edges = false;
    EdgeColour edgeColour = EdgeColour::White;
};

LineStyle lineStyle(const RacingLineSettings& chosen);

/// One flat piece of what is drawn on the road
struct LinePiece {
    /// Its near end's left and right, then its far end's
    std::array<std::array<float, 3>, 4> corners{};
    /// Not multiplied by its alpha
    std::array<float, 4> colour{};
};

/// The car, and what it brakes by
struct LineCar {
    /// m along the lap, and m/s
    double s = 0.0;
    double speed = 0.0;
    const BrakingGuide& guide;
};

/// The racing line's marks, one for each of the track's samples, lying on the road
class LineMarks {
public:
    /// @param track has to live as long
    /// @param ground the circuit's model's; none for the road the samples describe
    LineMarks(const Track& track, RacingLine line, LineStyle::Shape shape, Ground* ground);

    RacingLine line() const { return line_; }
    LineStyle::Shape shape() const { return shape_; }

    /// Those to draw, after what `out` has; their alpha doesn't have the style's opacity yet
    /// @param car its guide is for this line
    void add(std::vector<LinePiece>& out, const LineCar& car, const LineStyle& style) const;

private:
    using Corners = std::array<std::array<float, 3>, 4>;

    const Track& track_;
    RacingLine line_;
    LineStyle::Shape shape_;
    /// Pieces in each mark, and theirs one mark after the other
    std::size_t pieces_;
    std::vector<Corners> corners_;
};

/// A bright line and its glow along each edge of the road. Broken where the pit lane leaves the lap and joins
/// it. To be added to what is there.
class EdgeMarks {
public:
    /// @param track, ground as LineMarks has them
    /// @param pits the circuit's pit lane, if it has one; not needed afterwards
    EdgeMarks(const Track& track, const PitLane* pits, Ground* ground);

    /// Those to draw, after what `out` has
    void add(std::vector<LinePiece>& out, const LineCar& car, const LineStyle& style) const;

private:
    /// Left and right, each the line and its glow
    static constexpr std::size_t kPieces = 4;

    const Track& track_;
    std::vector<std::array<std::array<float, 3>, 4>> corners_;
    /// On the left and on the right
    std::array<std::vector<bool>, 2> drawn_;
};

} // namespace lcd
