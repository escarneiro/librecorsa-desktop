#include "sim/walls.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <utility>

namespace lcd {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// Shorter faces are dropped (m)
constexpr double kShortest = 0.05;
/// Faces are the same when their ends are, rounded to this many parts of a metre
constexpr double kRoundTo = 50.0;

/// A face that comes this near (m) to a wall's end meets it there
constexpr double kJoint = 0.06;

/// A drawn barrier's face steeper than this (|normal.y|) is a top or an underside, and one shorter than this
/// (m) a rounded end or a cap, not a wall
constexpr double kDrawnMostUp = 0.5;
constexpr double kDrawnShortest = 0.45;
/// But a rail bent round a tight corner is drawn in shorter faces: down to this long (m), they are a wall where they
/// join end to end into a run whose box is at least `kLeastRun` (m) from corner to corner
constexpr double kDrawnShortestInRun = 0.2;
constexpr double kLeastRun = 1.0;
/// Ends are joined when they are the same rounded to this (m)
constexpr double kJoinWithin = 0.01;

/// The triangle's two corners that are furthest apart seen from above, unless they are nearer than `shortest`,
/// `leftOut` drops them, or another triangle had the same
std::optional<std::pair<Vector3, Vector3>> footOf(const Vector3& a, const Vector3& b, const Vector3& c,
                                                  double shortest, const WallFilter* leftOut,
                                                  std::set<std::array<double, 4>>& seen) {
    const std::array<std::pair<const Vector3*, const Vector3*>, 3> sides{{{&a, &b}, {&b, &c}, {&a, &c}}};
    double longest = -1.0;
    const Vector3* start = &a;
    const Vector3* end = &b;
    for (const auto& [from, to] : sides) {
        const double size = js::hypot(from->x - to->x, from->z - to->z);
        if (size > longest) {
            longest = size;
            start = from;
            end = to;
        }
    }
    if (longest < shortest)
        return std::nullopt;
    // The same way round for both halves of a rectangle
    if (start->x > end->x || (start->x == end->x && start->z > end->z))
        std::swap(start, end);
    if (leftOut && (*leftOut)(start->x, start->z, end->x, end->z))
        return std::nullopt;
    const auto rounded = [](double v) { return js::round(v * kRoundTo); };
    if (!seen.insert({rounded(start->x), rounded(start->z), rounded(end->x), rounded(end->z)}).second)
        return std::nullopt;
    return std::pair(*start, *end);
}

/// A face as found, before its numbers are narrowed. `start` has the lower x.
struct Foot {
    Vector3 start, end;
    double low = 0.0;
    double high = 0.0;
};

/// Of `faces`, those that join end to end into a run long enough to be a wall
std::vector<Foot> inLongRuns(const std::vector<Foot>& faces) {
    std::vector<std::size_t> parent(faces.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto root = [&](std::size_t i) {
        while (parent[i] != i)
            i = parent[i] = parent[parent[i]];
        return i;
    };
    std::map<std::array<double, 2>, std::size_t> byEnd;
    for (std::size_t i = 0; i < faces.size(); i++)
        for (const Vector3* const end : {&faces[i].start, &faces[i].end}) {
            const auto [known, isNew] = byEnd.emplace(
                std::array{js::round(end->x / kJoinWithin), js::round(end->z / kJoinWithin)}, i);
            if (!isNew)
                parent[root(i)] = root(known->second);
        }
    std::map<std::size_t, LevelBox> boxes;
    for (std::size_t i = 0; i < faces.size(); i++) {
        const auto& [start, end, low, high] = faces[i];
        LevelBox& box = boxes.try_emplace(root(i), LevelBox{kInfinity, kInfinity, -kInfinity, -kInfinity}).first->second;
        box = {std::min({box.lowX, start.x, end.x}), std::min({box.lowZ, start.z, end.z}),
               std::max({box.highX, start.x, end.x}), std::max({box.highZ, start.z, end.z})};
    }
    std::vector<Foot> out;
    for (std::size_t i = 0; i < faces.size(); i++) {
        const LevelBox& box = boxes.at(root(i));
        if (js::hypot(box.highX - box.lowX, box.highZ - box.lowZ) >= kLeastRun)
            out.push_back(faces[i]);
    }
    return out;
}

bool isFinite(const Vector3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool isOutside(double share) {
    return share < 0.0 || share > 1.0;
}

/// A face's line, and where things are from it. `dx`, `dz` go along it.
struct Line {
    double ax, az;
    double dx, dz;
    double squared;

    explicit Line(const WallFace& face)
        : ax(face.ax), az(face.az), dx(face.bx - ax), dz(face.bz - az), squared(dx * dx + dz * dz) {}

    /// Of the way from `a` to `b`
    double shareAt(double x, double z) const { return ((x - ax) * dx + (z - az) * dz) / squared; }
};

bool isLevelWith(const WallFace& face, double height, double slack) {
    return !(height < face.low - slack || height > face.high + slack);
}

} // namespace

namespace {

std::vector<WallTriangle> trianglesOf(std::span<const Vector3> corners) {
    std::vector<WallTriangle> out;
    for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
        out.push_back({corners[i], corners[i + 1], corners[i + 2], false});
    return out;
}

} // namespace

Walls::Walls(std::span<const Vector3> corners) : Walls(make(trianglesOf(corners), {}, {})) {}

Walls::Walls(std::span<const WallTriangle> triangles, const RoadFacing& facesRoad, const WallFilter& leftOut)
    : Walls(make(triangles, facesRoad, leftOut)) {}

Walls::Made Walls::make(std::span<const WallTriangle> triangles, const RoadFacing& facesRoad,
                        const WallFilter& leftOut) {
    Made made;
    std::set<std::array<double, 4>> seen;
    const auto add = [&made](const Foot& foot) {
        const auto narrow = [](double v) { return static_cast<float>(v); };
        const auto& [start, end, low, high] = foot;
        made.faces.push_back({narrow(start.x), narrow(start.z), narrow(end.x), narrow(end.z), narrow(low), narrow(high)});
        made.boxes.push_back(LevelBox{start.x, std::min(start.z, end.z), end.x, std::max(start.z, end.z)});
    };
    std::vector<Foot> shorter;
    for (const auto& [a, b, c, drawn] : triangles) {
        if (!isFinite(a) || !isFinite(b) || !isFinite(c))
            continue;
        if (drawn) {
            // Upright, and with `facesRoad` facing the road: as a collider's one face along it
            const Vector3 e = cross(b - a, c - a);
            const double size = std::sqrt(e.x * e.x + e.y * e.y + e.z * e.z);
            if (!(size > 0) || std::abs(e.y) / size > kDrawnMostUp)
                continue;
            if (facesRoad && !facesRoad((a.x + b.x + c.x) / 3, (a.z + b.z + c.z) / 3, e.x / size, e.z / size))
                continue;
        }
        const auto foot = footOf(a, b, c, drawn ? kDrawnShortestInRun : kShortest, !drawn && leftOut ? &leftOut : nullptr, seen);
        if (!foot)
            continue;
        const auto& [start, end] = *foot;
        const Foot face{start, end, std::min({a.y, b.y, c.y}), std::max({a.y, b.y, c.y})};
        if (drawn && js::hypot(start.x - end.x, start.z - end.z) < kDrawnShortest)
            shorter.push_back(face);
        else
            add(face);
    }
    for (const Foot& face : inLongRuns(shorter))
        add(face);
    return made;
}

std::size_t Walls::near(GroundPoint place, double radius, std::span<const WallFace*> out) const {
    const auto [x, z] = place;
    const std::optional<CellGrid::Cells> cells =
        grid_.cellsOver({x - radius, z - radius, x + radius, z + radius});
    if (faces_.empty() || !cells)
        return 0;
    std::size_t count = 0;
    for (std::size_t row = cells->firstRow; row <= cells->lastRow; row++) {
        for (std::size_t column = cells->firstColumn; column <= cells->lastColumn; column++) {
            for (const std::uint32_t i : grid_.inCell(row * grid_.columns() + column)) {
                const WallFace* const face = &faces_[i];
                const Line line(*face);
                const double t = line.squared > 0.0 ? js::min(1.0, js::max(0.0, line.shareAt(x, z))) : 0.0;
                const double ex = line.ax + t * line.dx - x;
                const double ez = line.az + t * line.dz - z;
                if (ex * ex + ez * ez > radius * radius)
                    continue;
                // A long one is in several cells
                const auto end = out.begin() + static_cast<std::ptrdiff_t>(count);
                if (std::find(out.begin(), end, face) != end)
                    continue;
                if (count >= out.size())
                    return count;
                out[count++] = face;
            }
        }
    }
    return count;
}

// Normals are left as long as the face until one is picked: only signs and ratios matter before
WallHit cornerContact(NearWalls walls, const CornerPath& path, double slack) {
    const auto [px, py, pz] = path.corner;
    const auto [fromX, fromZ] = path.before;
    const auto [centreX, centreZ] = path.carCentre;
    double firstEntry = kInfinity;
    WallHit entered;
    double firstBetween = kInfinity;
    WallHit between;
    bool isBehind = false;
    for (const WallFace* const face : walls) {
        if (!isLevelWith(*face, py, slack))
            continue;
        const Line line(*face);
        if (line.squared < 1e-6)
            continue;
        double nx = -line.dz;
        double nz = line.dx;
        double centre = (centreX - line.ax) * nx + (centreZ - line.az) * nz;
        // With the car's centre on the face's line, neither side is the car's
        if (centre * centre < 1e-8 * line.squared)
            continue;
        if (centre < 0.0) {
            nx = -nx;
            nz = -nz;
            centre = -centre;
        }
        const double now = (px - line.ax) * nx + (pz - line.az) * nz;
        if (now >= 0.0)
            continue;
        const auto hit = [&] {
            const double inverse = 1.0 / std::sqrt(line.squared);
            return WallHit{-now * inverse, {nx * inverse, nz * inverse}};
        };
        // Through the face during the step
        const double before = (fromX - line.ax) * nx + (fromZ - line.az) * nz;
        if (before >= 0.0) {
            const double g = before / (before - now);
            if (!isOutside(line.shareAt(fromX + (px - fromX) * g, fromZ + (pz - fromZ) * g))) {
                if (g < firstEntry) {
                    firstEntry = g;
                    entered = hit();
                }
                continue;
            }
        }
        // Or it stands between the car's centre and the corner
        const double f = centre / (centre - now);
        const double t = line.shareAt(centreX + (px - centreX) * f, centreZ + (pz - centreZ) * f);
        if (isOutside(t) || f >= firstBetween)
            continue;
        firstBetween = f;
        isBehind = !isOutside(line.shareAt(px, pz));
        between = hit();
    }
    if (firstEntry != kInfinity)
        return entered;
    return firstBetween != kInfinity && isBehind ? between : WallHit{};
}

std::vector<std::size_t> convexHull(std::span<const GroundPoint> points) {
    std::vector<std::size_t> order(points.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t i, std::size_t j) {
        return points[i].x < points[j].x || (points[i].x == points[j].x && points[i].z < points[j].z);
    });
    const auto turn = [&](std::size_t o, std::size_t a, std::size_t b) {
        return (points[a].x - points[o].x) * (points[b].z - points[o].z) -
               (points[a].z - points[o].z) * (points[b].x - points[o].x);
    };
    // One half from the first point to the last, the other back again, each without its last point
    std::vector<std::size_t> hull;
    for (int half = 0; half < 2; half++) {
        const std::size_t start = hull.size();
        for (const std::size_t i : order) {
            while (hull.size() >= start + 2 && turn(hull[hull.size() - 2], hull.back(), i) <= 0.0)
                hull.pop_back();
            hull.push_back(i);
        }
        if (!hull.empty())
            hull.pop_back();
        std::reverse(order.begin(), order.end());
    }
    return hull;
}

void outlineEdges(std::span<const GroundPoint> corners, std::span<OutlineEdge> out) {
    if (corners.empty())
        return;
    GroundPoint a = corners.back();
    for (std::size_t i = 0; i < corners.size(); i++) {
        const GroundPoint b = corners[i];
        const double dx = b.x - a.x;
        const double dz = b.z - a.z;
        const double hypot = js::hypot(dx, dz);
        const double size = hypot > 0.0 ? hypot : 1.0;
        OutlineEdge edge{{-dz / size, dx / size}};
        edge.distance = edge.normal.x * a.x + edge.normal.z * a.z;
        if (edge.distance < 0.0)
            edge = {{-edge.normal.x, -edge.normal.z}, -edge.distance};
        out[i] = edge;
        a = b;
    }
}

namespace {

/// The way off a wall at one of its ends, when the faces that meet there are within 30 degrees of a straight
/// line
std::optional<GroundPoint> offSmoothJoint(NearWalls walls, GroundPoint end, const Outline& outline,
                                          double slack) {
    static const double kStraight = js::cos((30.0 * std::numbers::pi) / 180.0);
    int faces = 0;
    GroundPoint first;
    // The sum of their directions, turned to agree
    GroundPoint sum;
    // The car's side of the wall, by the face whose line is furthest from its centre
    double side = 0.0;
    double furthest = -1.0;
    for (const WallFace* const face : walls) {
        if (!isLevelWith(*face, outline.height, slack))
            continue;
        const Line line(*face);
        if (line.squared < 1e-6)
            continue;
        const double t = js::min(1.0, js::max(0.0, line.shareAt(end.x, end.z)));
        const double gx = line.ax + t * line.dx - end.x;
        const double gz = line.az + t * line.dz - end.z;
        if (gx * gx + gz * gz > kJoint * kJoint)
            continue;
        const double size = std::sqrt(line.squared);
        GroundPoint way{line.dx / size, line.dz / size};
        if (faces == 0) {
            first = way;
        } else {
            const double agreement = way.x * first.x + way.z * first.z;
            if (std::abs(agreement) < kStraight)
                return std::nullopt;
            if (agreement < 0.0)
                way = {-way.x, -way.z};
        }
        sum = {sum.x + way.x, sum.z + way.z};
        const double centre = (outline.centre.x - line.ax) * -way.z + (outline.centre.z - line.az) * way.x;
        if (std::abs(centre) > furthest) {
            furthest = std::abs(centre);
            side = js::sign(centre);
        }
        faces++;
    }
    const double size = js::hypot(sum.x, sum.z);
    if (faces < 2 || !(size > 1e-6) || side == 0.0)
        return std::nullopt;
    return GroundPoint{(-sum.z / size) * side, (sum.x / size) * side};
}

} // namespace

WallEndHit endInOutline(NearWalls walls, const Outline& outline, double slack) {
    WallEndHit deepest;
    for (const WallFace* const face : walls) {
        if (!isLevelWith(*face, outline.height, slack))
            continue;
        for (const GroundPoint end : {GroundPoint{face->ax, face->az}, GroundPoint{face->bx, face->bz}}) {
            const double rx = end.x - outline.centre.x;
            const double rz = end.z - outline.centre.z;
            if (rx * rx + rz * rz > outline.radius * outline.radius)
                continue;
            const auto beyond = [&](const OutlineEdge& edge) {
                return rx * edge.normal.x + rz * edge.normal.z - edge.distance;
            };
            const OutlineEdge* nearest = nullptr;
            double nearestBeyond = -kInfinity;
            bool inside = true;
            for (const OutlineEdge& edge : outline.edges) {
                const double d = beyond(edge);
                if (d >= 0.0) {
                    inside = false;
                    break;
                }
                if (d > nearestBeyond) {
                    nearestBeyond = d;
                    nearest = &edge;
                }
            }
            if (!inside || nearest == nullptr || -nearestBeyond <= deepest.depth)
                continue;
            double depth = -nearestBeyond;
            GroundPoint way{-nearest->normal.x, -nearest->normal.z};
            if (const std::optional<GroundPoint> off = offSmoothJoint(walls, end, outline, slack)) {
                // How far the car has to go that way for the end to leave its outline
                double distance = kInfinity;
                for (const OutlineEdge& edge : outline.edges) {
                    const double against = off->x * edge.normal.x + off->z * edge.normal.z;
                    if (!(against >= 0.0))
                        distance = js::min(distance, beyond(edge) / against);
                }
                // Unless it is much further than through the side
                if (distance <= 3.0 * depth + kJoint) {
                    depth = distance;
                    way = *off;
                }
            }
            if (depth <= deepest.depth)
                continue;
            deepest.depth = depth;
            deepest.normal = way;
            deepest.place = end;
        }
    }
    return deepest;
}

std::optional<WallCrossing> firstCrossing(NearWalls walls, GroundPoint from, GroundPoint to, double height,
                                          double slack) {
    const double rx = to.x - from.x;
    const double rz = to.z - from.z;
    std::optional<WallCrossing> first;
    for (const WallFace* const face : walls) {
        if (!isLevelWith(*face, height, slack))
            continue;
        const Line line(*face);
        const double area = rx * line.dz - rz * line.dx;
        if (std::abs(area) < 1e-12)
            continue;
        const double qx = line.ax - from.x;
        const double qz = line.az - from.z;
        const double share = (qx * line.dz - qz * line.dx) / area;
        if (isOutside(share) || isOutside((qx * rz - qz * rx) / area) || (first && share >= first->share))
            continue;
        const double size = js::hypot(line.dx, line.dz);
        GroundPoint normal{-line.dz / size, line.dx / size};
        if ((from.x - line.ax) * normal.x + (from.z - line.az) * normal.z < 0.0)
            normal = {-normal.x, -normal.z};
        const double past = -((to.x - line.ax) * normal.x + (to.z - line.az) * normal.z);
        first = {share, {js::max(0.0, past), normal}};
    }
    return first;
}

} // namespace lcd
