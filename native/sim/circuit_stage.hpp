#pragma once

#include "sim/track.hpp"

#include <optional>
#include <span>
#include <vector>

/// The circuit as the show before a round draws it: from its centreline alone, seen from high above by a
/// camera that goes round it, with the road standing on walls (the web's `circuit-stage.ts`)
namespace lcd {

struct CircuitStage {
    struct Point {
        /// From the circuit's middle (m), its heights enlarged
        Vector3 at;
        double s = 0.0;
        /// The share of the lap
        double u = 0.0;
        int sector = 1;
    };
    struct Turn {
        int number = 0;
        /// Its apex, one of the points
        std::size_t at = 0;
    };
    struct Sector {
        int sector = 1;
        std::size_t start = 0;
        std::size_t middle = 0;
    };
    // Shares of the radius
    static constexpr double kWall = 0.145;
    static constexpr double kHalfRoad = 0.022;

    std::vector<Point> points;
    std::vector<Turn> turns;
    /// Half its largest extent (m)
    double radius = 0.0;
    /// Highest less lowest (m), as it is
    double rise = 0.0;
    bool closed = true;

    std::vector<Sector> sectors() const;
    /// How far the camera has gone round, so long into the show: at first the start's straight lies across
    double yaw(double time) const;
};
/// None for a road too short to draw
std::optional<CircuitStage> circuitStage(const Track& track);

struct StageView {
    double yaw = 0.0;
    /// How steeply it looks down (rad)
    double pitch = 0.0;
    double width = 0.0;
    double height = 0.0;
    /// Of the circuit's middle in the picture
    double middleX = 0.0;
    double middleY = 0.0;
    /// Of the shorter side, what the circuit takes
    double fill = 0.0;
};
struct StagePoint {
    double x = 0.0;
    double y = 0.0;
    /// From the eye
    double depth = 0.0;
};
StagePoint projected(const CircuitStage& stage, const StageView& view, const Vector3& at);

/// How brightly the light from the front left falls on a wall between two points
double wallLight(const Vector3& a, const Vector3& b, double yaw);

} // namespace lcd
