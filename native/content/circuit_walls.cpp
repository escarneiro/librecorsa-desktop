#include "content/circuit_walls.hpp"

#include "content/stored_number.hpp"
#include "content/three_tree.hpp"
#include "core/jsmath.hpp"
#include "core/matrix.hpp"
#include "sim/pit_lane.hpp"

#include <algorithm>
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

} // namespace

std::vector<WallTriangle> wallTriangles(const Model& model, const std::vector<std::string>& barrierMeshes) {
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    // The walls in the tree's order, each with all under it
    std::vector<std::pair<std::size_t, bool>> walls;
    tree.traverse([&](std::size_t o) {
        const ThreeObject& object = tree.objects[o];
        const auto collider = object.userData.find("collider");
        if ((collider != object.userData.end() && *collider == "wall") || object.name.starts_with("Track_Collider_Wall"))
            walls.emplace_back(o, false);
        else if (!barrierMeshes.empty() && object.mesh && namesBarrier(object.name, barrierMeshes))
            walls.emplace_back(o, true);
    });
    std::vector<WallTriangle> out;
    for (const auto& [wall, drawn] : walls)
        tree.traverse(wall, [&](std::size_t o) {
            const ThreeObject& object = tree.objects[o];
            if (!object.mesh)
                return;
            const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
            const auto corner = [&](std::uint32_t i) {
                const auto& p = part.vertices[i].position;
                const auto value = [&](std::size_t c) { return storedValue(p[c], part.positionType, part.positionNormalized); };
                return transformed({value(0), value(1), value(2)}, object.world);
            };
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3)
                out.push_back({corner(part.indices[i]), corner(part.indices[i + 1]), corner(part.indices[i + 2]), drawn});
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
    const std::vector<std::string> none;
    const std::vector<WallTriangle> triangles = wallTriangles(model, data.mesh ? data.mesh->barrierMeshes : none);
    std::optional<WallFilter> pit;
    if (data.pitLane)
        if (const std::optional<PitLane> lane = PitLane::build(*data.pitLane, track, data.pitBoxes))
            pit = pitLaneWallFilter(*lane);
    return Walls(triangles, [&track](double x, double z, double nx, double nz) { return facesRoad(track, x, z, nx, nz); },
                 pit ? *pit : WallFilter());
}

} // namespace lcd
