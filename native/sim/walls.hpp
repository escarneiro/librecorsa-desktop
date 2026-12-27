#pragma once

#include "core/vector3.hpp"
#include "sim/cell_grid.hpp"
#include "sim/ground.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace lcd {

/// An upright piece of barrier, seen from above: a line from `a` to `b`
struct WallFace {
    float ax, az;
    float bx, bz;
    float low, high;
};

/// Whether a wall collider's face from (ax, az) to (bx, bz) is left out
using WallFilter = std::function<bool(double ax, double az, double bx, double bz)>;
/// Whether a face at (x, z) whose level normal is (nx, nz) faces the road
using RoadFacing = std::function<bool(double x, double z, double nx, double nz)>;

/// A triangle of a barrier's model, in the world: of a wall collider, or of a barrier drawn for the eye
struct WallTriangle {
    Vector3 a, b, c;
    bool drawn = false;
};

/// A circuit's barriers. Nothing in it changes once made, so threads can share it.
class Walls {
public:
    /// `corners` has three for each triangle of the barriers' model. Both halves of a rectangle make one
    /// face. Throws std::runtime_error when they are spread too far.
    explicit Walls(std::span<const Vector3> corners);
    /// The same, of colliders and drawn barriers (the web's `TrackWallQuery`). A drawn barrier keeps only its
    /// upright faces at least 0.45 m long, or 0.2 m where they join end to end into a run of a metre, and with
    /// `facesRoad` those facing the road; `leftOut` drops faces of colliders only
    Walls(std::span<const WallTriangle> triangles, const RoadFacing& facesRoad, const WallFilter& leftOut);

    const std::vector<WallFace>& faces() const { return faces_; }

    /// The faces that come within `radius` of a place; no more than there is room for in `out`. Returns how
    /// many.
    std::size_t near(GroundPoint place, double radius, std::span<const WallFace*> out) const;

private:
    struct Made {
        std::vector<WallFace> faces;
        std::vector<std::optional<LevelBox>> boxes;
    };
    static Made make(std::span<const WallTriangle> triangles, const RoadFacing& facesRoad,
                     const WallFilter& leftOut);
    explicit Walls(Made made) : faces_(std::move(made.faces)), grid_(made.boxes) {}

    std::vector<WallFace> faces_;
    CellGrid grid_;
};

/// The faces that `near` gave
using NearWalls = std::span<const WallFace* const>;

/// How a barrier pushes a car back
struct WallHit {
    /// Metres past the face; 0 without contact
    double depth = 0.0;
    /// The way out, one metre long
    GroundPoint normal;
};

/// The car, when one of its corners is checked. Everything is in the world.
struct CornerPath {
    Vector3 corner;
    /// Where the corner was at the start of the step
    GroundPoint before;
    GroundPoint carCentre;
};

/// Whether a corner of the car is through a barrier: the first face that it went into during the step, from
/// the car's side, or one that it was already behind. Not a face that it only went round the end of. Faces
/// more than `slack` over or under the corner don't count.
WallHit cornerContact(NearWalls walls, const CornerPath& path, double slack);

/// One side of the car's outline, around its centre
struct OutlineEdge {
    /// Outwards, one metre long
    GroundPoint normal;
    /// From the centre
    double distance = 0.0;
};

/// The points on the outside of them all, in order around it
std::vector<std::size_t> convexHull(std::span<const GroundPoint> points);

/// The sides between corners that go around the car's centre, which is at 0. Side i ends at corner i. `out`
/// is as long as `corners`.
void outlineEdges(std::span<const GroundPoint> corners, std::span<OutlineEdge> out);

struct Outline {
    GroundPoint centre;
    double height = 0.0;
    std::span<const OutlineEdge> edges;
    /// No corner is further from the centre
    double radius = 0.0;
};

struct WallEndHit : WallHit {
    /// Of the wall's end
    GroundPoint place;
};

/// The end or corner of a barrier that is deepest inside the car's outline, where no corner of the car
/// touches it. It pushes through the nearest side of the car; but along a wall that is nearly straight there,
/// straight away from the wall, so that a car sliding along it doesn't catch on its joints.
WallEndHit endInOutline(NearWalls walls, const Outline& outline, double slack);

struct WallCrossing {
    /// Of the path, 0 to 1
    double share = 0.0;
    /// `depth` is how far the path's end is past the wall
    WallHit hit;
};

/// The first wall that a straight path at this height goes through
std::optional<WallCrossing> firstCrossing(NearWalls walls, GroundPoint from, GroundPoint to, double height,
                                          double slack);

} // namespace lcd
