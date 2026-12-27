#pragma once

#include "content/model.hpp"
#include "render/racing_line_look.hpp"
#include "sim/track.hpp"

#include <array>
#include <optional>
#include <vector>

/// The start's lights at the circuit (`scene-builder.ts`: its pods and a converted circuit's own lamps)
namespace lcd {

/// Five red lamps and, on some circuits, green ones: those of the circuit's model that Assetto Corsa's names
/// tell of, else five of ours on its gantry.
///
/// Otherwise than in the web, on a circuit with neither lamps nor a gantry ours hang in the air only while a
/// race waits for them; and none shows in mirrors or reflections.
class StartLamps {
public:
    StartLamps() = default;
    /// @param circuit its own model; none for the road and the bridges made of its samples
    StartLamps(const Track& track, const Model* circuit);

    /// The circuit's own are used
    bool own() const { return own_; }
    /// Those to draw, after what `out` has
    /// @param red so many of the five; none when no race waits at the lights, and they are green
    void add(std::vector<LinePiece>& out, std::optional<int> red) const;

private:
    using Corners = std::array<std::array<float, 3>, 4>;

    void hang(const Vector3& middle, double inFront, double apart, const TrackSample& at);

    /// The five, from the left
    std::array<std::vector<Corners>, 5> lamps_;
    std::vector<Corners> green_;
    bool own_ = false;
    bool onGantry_ = false;
};

} // namespace lcd
