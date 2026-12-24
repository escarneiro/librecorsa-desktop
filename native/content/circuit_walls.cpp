#include "content/circuit_walls.hpp"

#include "content/stored_number.hpp"
#include "content/three_tree.hpp"
#include "core/jsmath.hpp"
#include "core/matrix.hpp"
#include "sim/pit_lane.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lcd {

namespace {

/// The mesh's name, or one of its exported parts (`<name>_chunk` and digits)
bool namesBarrier(const std::string& name, const std::vector<std::string>& barrierMeshes) {
    return std::ranges::any_of(barrierMeshes, [&](const std::string& b) {
        if (name == b)
            return true;
        const std::string chunk = b + "_chunk";
        if (!name.starts_with(chunk) || name.size() == chunk.size())
            return false;
        return std::all_of(name.begin() + static_cast<std::ptrdiff_t>(chunk.size()), name.end(),
                           [](char c) { return c >= '0' && c <= '9'; });
    });
}

/// Whether (x, z) lies inside the outline (even-odd rule)
bool inside(const std::vector<std::array<double, 2>>& outline, double x, double z) {
    bool in = false;
    for (std::size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++) {
        const auto& [xi, zi] = outline[i];
        const auto& [xj, zj] = outline[j];
        if ((zi > z) != (zj > z) && x < ((xj - xi) * (z - zi)) / (zj - zi) + xi)
            in = !in;
    }
    return in;
}

using Areas = std::vector<const DrawnBarrierArea*>;

struct FoundWall {
    std::size_t object;
    bool drawn = false;
    /// For a drawn barrier that is a wall in some places only
    Areas areas;
};

} // namespace

std::vector<WallTriangle> wallTriangles(const Model& model, const TrackMesh& mesh) {
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    // The walls in the tree's order, each with all under it
    std::vector<FoundWall> walls;
    tree.traverse([&](std::size_t o) {
        const ThreeObject& object = tree.objects[o];
        const auto collider = object.userData.find("collider");
        if ((collider != object.userData.end() && *collider == "wall") || object.name.starts_with("Track_Collider_Wall"))
            walls.push_back({o, false, {}});
        else if (object.mesh && namesBarrier(object.name, mesh.barrierMeshes))
            walls.push_back({o, true, {}});
        else if (object.mesh) {
            Areas areas;
            for (const DrawnBarrierArea& area : mesh.barrierAreas)
                if (namesBarrier(object.name, area.meshes))
                    areas.push_back(&area);
            if (!areas.empty())
                walls.push_back({o, true, std::move(areas)});
        }
    });
    std::vector<WallTriangle> out;
    for (const FoundWall& wall : walls)
        tree.traverse(wall.object, [&](std::size_t o) {
            const ThreeObject& object = tree.objects[o];
            if (!object.mesh)
                return;
            const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
            const auto corner = [&](std::uint32_t i) {
                const auto& p = part.vertices[i].position;
                const auto value = [&](std::size_t c) { return storedValue(p[c], part.positionType, part.positionNormalized); };
                return transformed({value(0), value(1), value(2)}, object.world);
            };
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                const WallTriangle made{corner(part.indices[i]), corner(part.indices[i + 1]), corner(part.indices[i + 2]),
                                        wall.drawn};
                const double x = (made.a.x + made.b.x + made.c.x) / 3;
                const double z = (made.a.z + made.b.z + made.c.z) / 3;
                if (wall.areas.empty() ||
                    std::ranges::any_of(wall.areas, [&](const DrawnBarrierArea* area) { return inside(area->within, x, z); }))
                    out.push_back(made);
            }
        });
    return out;
}

bool facesRoad(const Track& track, double x, double z, double nx, double nz) {
    const Track::Projection p = track.project(x, z);
    const Vector3& b = p.sample.binormal;
    double length = js::hypot(b.x, b.z);
    if (!(length != 0.0))
        length = 1.0;
    return (-js::sign(p.lateral) * (nx * b.x + nz * b.z)) / length > 0.5;
}

Walls circuitWalls(const Model& model, const Track& track) {
    const TrackData& data = track.data();
    const std::vector<WallTriangle> triangles = wallTriangles(model, data.mesh.value_or(TrackMesh{}));
    std::optional<WallFilter> pit;
    if (data.pitLane)
        if (const std::optional<PitLane> lane = PitLane::build(*data.pitLane, track, data.pitBoxes))
            pit = pitLaneWallFilter(*lane);
    return Walls(triangles, [&track](double x, double z, double nx, double nz) { return facesRoad(track, x, z, nx, nz); },
                 pit ? *pit : WallFilter());
}

} // namespace lcd
