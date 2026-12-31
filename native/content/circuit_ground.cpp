#include "content/circuit_ground.hpp"

#include "content/three_tree.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr const char* kRoadCollider = "Track_Collider_Road";
constexpr double kInfinity = std::numeric_limits<double>::infinity();

/// Math.min and Math.max of several
template <typename... More> double least(double a, double b, More... more) {
    if constexpr (sizeof...(more) == 0)
        return js::min(a, b);
    else
        return least(js::min(a, b), more...);
}
template <typename... More> double most(double a, double b, More... more) {
    if constexpr (sizeof...(more) == 0)
        return js::max(a, b);
    else
        return most(js::max(a, b), more...);
}

std::optional<Surface> surfaceOf(const Json& userData) {
    const auto found = userData.find("surface");
    if (found == userData.end() || !found->is_string())
        return std::nullopt;
    return surfaceNamed(found->get<std::string>());
}

std::optional<double> numberOf(const Json& userData, const char* key) {
    const auto found = userData.find(key);
    if (found == userData.end() || !found->is_number())
        return std::nullopt;
    return found->get<double>();
}

/// Only the value true
bool isTrue(const Json& userData, const char* key) {
    const auto found = userData.find(key);
    return found != userData.end() && found->is_boolean() && found->get<bool>();
}

/// A mesh's triangles as Three.js keeps them (a BufferGeometry): what the fitting changes. Objects drawing one mesh share
/// it, as Three.js's copies of a mesh share their geometry.
struct Geometry {
    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 2>> texture;
    /// None when the corners come one after another
    std::optional<std::vector<std::uint32_t>> indices;

    std::size_t corners() const { return indices ? indices->size() : positions.size(); }
    std::uint32_t corner(std::size_t i) const { return indices ? (*indices)[i] : static_cast<std::uint32_t>(i); }
};

/// The circuit's loaded model, as the web's code that reads its ground sees it
struct GroundScene {
    ThreeTree tree;
    std::vector<Geometry> geometries;
    /// For each object, its geometry if it is a mesh
    std::vector<std::optional<std::size_t>> geometryOf;

    explicit GroundScene(const Model& model) : tree(threeTree(model, "CircuitTrack")) {
        std::map<std::pair<std::size_t, std::size_t>, std::size_t> made;
        geometryOf.resize(tree.objects.size());
        for (std::size_t at = 0; at < tree.objects.size(); at++) {
            const ThreeObject& object = tree.objects[at];
            if (!object.mesh)
                continue;
            const auto key = std::pair(*object.mesh, object.part);
            auto found = made.find(key);
            if (found == made.end()) {
                const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
                Geometry geometry;
                for (const Vertex& v : part.vertices) {
                    geometry.positions.push_back(v.position);
                    geometry.texture.push_back(v.uv);
                }
                geometry.indices = part.indices;
                geometries.push_back(std::move(geometry));
                found = made.emplace(key, geometries.size() - 1).first;
            }
            geometryOf[at] = found->second;
        }
    }

    Vector3 world(std::size_t object, std::uint32_t vertex) const {
        const auto& p = geometries[*geometryOf[object]].positions[vertex];
        return transformed({p[0], p[1], p[2]}, tree.objects[object].world);
    }
};

// ---- conformTrackSurfaceColliders

/// The closest place on a triangle to a place, on the level plane, with its height there
struct Closest {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double d2 = 0.0;
};

Closest closestOnTriangle(double px, double pz, const double* t) {
    const double ax = t[0], ay = t[1], az = t[2];
    const double bx = t[3], by = t[4], bz = t[5];
    const double cx = t[6], cy = t[7], cz = t[8];
    const double abx = bx - ax;
    const double abz = bz - az;
    const double acx = cx - ax;
    const double acz = cz - az;
    const double apx = px - ax;
    const double apz = pz - az;
    const double d1 = abx * apx + abz * apz;
    const double d2 = acx * apx + acz * apz;
    if (d1 <= 0.0 && d2 <= 0.0)
        return {ax, ay, az, apx * apx + apz * apz};
    const double bpx = px - bx;
    const double bpz = pz - bz;
    const double d3 = abx * bpx + abz * bpz;
    const double d4 = acx * bpx + acz * bpz;
    if (d3 >= 0.0 && d4 <= d3)
        return {bx, by, bz, bpx * bpx + bpz * bpz};
    const auto at = [&](double x, double y, double z) {
        const double dx = px - x;
        const double dz = pz - z;
        return Closest{x, y, z, dx * dx + dz * dz};
    };
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        const double v = d1 / (d1 - d3);
        return at(ax + v * abx, ay + v * (by - ay), az + v * abz);
    }
    const double cpx = px - cx;
    const double cpz = pz - cz;
    const double d5 = abx * cpx + abz * cpz;
    const double d6 = acx * cpx + acz * cpz;
    if (d6 >= 0.0 && d5 <= d6)
        return {cx, cy, cz, cpx * cpx + cpz * cpz};
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        const double w = d2 / (d2 - d6);
        return at(ax + w * acx, ay + w * (cy - ay), az + w * acz);
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
        const double w = (d4 - d3) / (d4 - d3 + (d5 - d6));
        return at(bx + w * (cx - bx), by + w * (cy - by), bz + w * (cz - bz));
    }
    const double denom = 1.0 / (va + vb + vc);
    const double v = vb * denom;
    const double w = vc * denom;
    return at(ax + abx * v + acx * w, ay + (by - ay) * v + (cy - ay) * w, az + abz * v + acz * w);
}

/// The road's surface near a place: its nearest point and the slope from there
struct RoadNear {
    double plane;
    double out;
    double edgeX, edgeY, edgeZ;
    double nx, ny, nz;
};

/// `conformTrackSurfaceColliders`: the road collider and the off-road bands near the road (`Track_Surface_Road`,
/// `Track_Surface_Apron`) moved onto its surface carried on out, so that they meet its edge without steps; with
/// `scanRunoff` the road collider only
void conform(GroundScene& scene, bool scanRunoff) {
    constexpr double kCell = 12.0;
    std::vector<std::size_t> roads;
    std::vector<std::size_t> offroads;
    scene.tree.traverse([&](std::size_t at) {
        if (!scene.geometryOf[at])
            return;
        const std::string& name = scene.tree.objects[at].name;
        if (name == "Track_Surface_Road" || name == "Track_Surface_Apron")
            roads.push_back(at);
        else if (name == kRoadCollider || (!scanRunoff && (name == "Track_Surface_Runoff" ||
                                                          name == "Track_Surface_Gravel" || name == "Track_Surface_Grass")))
            offroads.push_back(at);
    });
    if (roads.empty() || offroads.empty())
        return;

    std::vector<double> tris;
    std::vector<double> norms;
    double minX = kInfinity, minZ = kInfinity, maxX = -kInfinity, maxZ = -kInfinity;
    for (const std::size_t road : roads) {
        const Geometry& g = scene.geometries[*scene.geometryOf[road]];
        for (std::size_t i = 0; i + 2 < g.corners(); i += 3) {
            const Vector3 a = scene.world(road, g.corner(i));
            const Vector3 b = scene.world(road, g.corner(i + 1));
            const Vector3 c = scene.world(road, g.corner(i + 2));
            const double e1x = b.x - a.x, e1y = b.y - a.y, e1z = b.z - a.z;
            const double e2x = c.x - a.x, e2y = c.y - a.y, e2z = c.z - a.z;
            double nx = e1y * e2z - e1z * e2y;
            double ny = e1z * e2x - e1x * e2z;
            double nz = e1x * e2y - e1y * e2x;
            const double length = js::hypot(nx, ny, nz);
            if (length < 1e-6)
                continue;
            if (ny < 0.0) {
                nx = -nx;
                ny = -ny;
                nz = -nz;
            }
            nx /= length;
            ny /= length;
            nz /= length;
            if (ny < 0.5)
                continue;
            tris.insert(tris.end(), {a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z});
            norms.insert(norms.end(), {nx, ny, nz});
            minX = least(minX, a.x, b.x, c.x);
            maxX = most(maxX, a.x, b.x, c.x);
            minZ = least(minZ, a.z, b.z, c.z);
            maxZ = most(maxZ, a.z, b.z, c.z);
        }
    }
    const std::size_t count = tris.size() / 9;
    if (count == 0)
        return;

    const auto columns = static_cast<std::ptrdiff_t>(js::max(1.0, std::ceil((maxX - minX) / kCell)));
    const auto rows = static_cast<std::ptrdiff_t>(js::max(1.0, std::ceil((maxZ - minZ) / kCell)));
    std::vector<std::vector<std::size_t>> buckets(static_cast<std::size_t>(columns * rows));
    for (std::size_t t = 0; t < count; t++) {
        const double* o = &tris[t * 9];
        const auto x0 = static_cast<std::ptrdiff_t>(js::max(0.0, std::floor((least(o[0], o[3], o[6]) - minX) / kCell)));
        const auto x1 = static_cast<std::ptrdiff_t>(
            js::min(static_cast<double>(columns - 1), std::floor((most(o[0], o[3], o[6]) - minX) / kCell)));
        const auto z0 = static_cast<std::ptrdiff_t>(js::max(0.0, std::floor((least(o[2], o[5], o[8]) - minZ) / kCell)));
        const auto z1 = static_cast<std::ptrdiff_t>(
            js::min(static_cast<double>(rows - 1), std::floor((most(o[2], o[5], o[8]) - minZ) / kCell)));
        for (std::ptrdiff_t cz = z0; cz <= z1; cz++)
            for (std::ptrdiff_t cx = x0; cx <= x1; cx++)
                buckets[static_cast<std::size_t>(cz * columns + cx)].push_back(t);
    }

    // Each corner's normal, from all the triangles that meet there (corners within 10 cm across, 20 cm up are one)
    const auto cornerKey = [&](std::size_t t, std::size_t k) {
        const double* p = &tris[t * 9 + k * 3];
        return std::array<double, 3>{js::round(p[0] * 10.0), js::round(p[1] * 5.0), js::round(p[2] * 10.0)};
    };
    std::map<std::array<double, 3>, std::array<double, 3>> cornerNormals;
    for (std::size_t t = 0; t < count; t++)
        for (std::size_t k = 0; k < 3; k++) {
            const auto [found, fresh] = cornerNormals.try_emplace(cornerKey(t, k), std::array{norms[t * 3], norms[t * 3 + 1], norms[t * 3 + 2]});
            if (!fresh)
                for (std::size_t i = 0; i < 3; i++)
                    found->second[i] += norms[t * 3 + i];
        }
    for (std::size_t t = 0; t < count; t++) {
        double sx = 0.0, sy = 0.0, sz = 0.0;
        for (std::size_t k = 0; k < 3; k++) {
            const auto& n = cornerNormals.at(cornerKey(t, k));
            sx += n[0];
            sy += n[1];
            sz += n[2];
        }
        double length = js::hypot(sx, sy, sz);
        // `|| 1`
        if (length == 0.0 || std::isnan(length))
            length = 1.0;
        norms[t * 3] = sx / length;
        norms[t * 3 + 1] = sy / length;
        norms[t * 3 + 2] = sz / length;
    }

    const auto road = [&](double x, double y, double z) -> std::optional<RoadNear> {
        const double cx0 = std::floor((x - minX) / kCell);
        const double cz0 = std::floor((z - minZ) / kCell);
        Closest best{0.0, 0.0, 0.0, kInfinity};
        std::optional<std::size_t> bestT;
        for (int dz = -1; dz <= 1; dz++) {
            const double cz = cz0 + dz;
            if (!(cz >= 0.0 && cz < static_cast<double>(rows)))
                continue;
            for (int dx = -1; dx <= 1; dx++) {
                const double cx = cx0 + dx;
                if (!(cx >= 0.0 && cx < static_cast<double>(columns)))
                    continue;
                for (const std::size_t t : buckets[static_cast<std::size_t>(cz * static_cast<double>(columns) + cx)]) {
                    const double* o = &tris[t * 9];
                    if (std::abs(o[1] - y) > 4.0)
                        continue;
                    const Closest cp = closestOnTriangle(x, z, o);
                    if (cp.d2 < best.d2 && std::abs(cp.y - y) < 3.5) {
                        best = cp;
                        bestT = t;
                    }
                }
            }
        }
        if (!bestT)
            return std::nullopt;
        const double out = std::sqrt(best.d2);
        const double nx = norms[*bestT * 3], ny = norms[*bestT * 3 + 1], nz = norms[*bestT * 3 + 2];
        const double slope = clamp(-(nx * (x - best.x) + nz * (z - best.z)) / js::max(0.5, ny), -0.65 * out, 0.65 * out);
        return RoadNear{best.y + slope, out, best.x, best.y, best.z, nx, ny, nz};
    };

    std::map<std::array<double, 3>, std::optional<RoadNear>> known;
    for (const std::size_t offroad : offroads) {
        Geometry& g = scene.geometries[*scene.geometryOf[offroad]];
        const Matrix& toWorld = scene.tree.objects[offroad].world;
        const Matrix toLocal = inverted(toWorld);
        const auto put = [&](std::size_t i, double x, double y, double z) {
            const Vector3 local = transformed({x, y, z}, toLocal);
            g.positions[i] = {static_cast<float>(local.x), static_cast<float>(local.y), static_cast<float>(local.z)};
        };
        const bool collider = scene.tree.objects[offroad].name == kRoadCollider;
        for (std::size_t i = 0; i < g.positions.size(); i++) {
            const auto& p = g.positions[i];
            const Vector3 w = transformed({p[0], p[1], p[2]}, toWorld);
            const double x = w.x, y = w.y, z = w.z;
            const std::array<double, 3> key{js::round(x * 20.0), js::round(y * 5.0), js::round(z * 20.0)};
            auto found = known.find(key);
            if (found == known.end())
                found = known.emplace(key, road(x, y, z)).first;
            const std::optional<RoadNear>& r = found->second;
            if (!r || r->out > 10.0 || std::abs(y - r->plane) > 3.5)
                continue;
            if (collider) {
                if (r->out > 0.8 && r->out < 2.2) {
                    // The collider's outer row, carried out nearly twice as far on the road's slope
                    constexpr double scale = 1.95;
                    const double nx = r->edgeX + (x - r->edgeX) * scale;
                    const double nz = r->edgeZ + (z - r->edgeZ) * scale;
                    const double out = r->out * scale;
                    const double dy = clamp(-(r->nx * (nx - r->edgeX) + r->nz * (nz - r->edgeZ)) / js::max(0.5, r->ny),
                                            -0.65 * out, 0.65 * out);
                    put(i, nx, r->edgeY + dy, nz);
                } else {
                    put(i, x, r->plane, z);
                }
            } else {
                const double most = r->out <= 0.35 ? 0.002 : js::min(0.08, 0.015 * (r->out - 0.35));
                put(i, x, clamp(y, r->plane - most, r->plane + most), z);
            }
        }
    }
}

// ---- clearOffroadOverRoad

constexpr double kGridCell = 4.0;

/// The web's `buildCsrGrid` and its lookup of one cell
struct RoadGrid {
    double minX = 0.0, minZ = 0.0;
    std::size_t columns = 1, rows = 1;
    std::vector<std::uint32_t> starts;
    std::vector<std::uint32_t> items;

    RoadGrid(const std::vector<double>& road, double maxX, double maxZ) {
        const std::size_t count = road.size() / 9;
        minX = kInfinity;
        minZ = kInfinity;
        for (std::size_t i = 0; i < road.size(); i += 3) {
            minX = js::min(minX, road[i]);
            minZ = js::min(minZ, road[i + 2]);
        }
        columns = static_cast<std::size_t>(js::max(1.0, std::ceil((maxX - minX) / kGridCell)));
        rows = static_cast<std::size_t>(js::max(1.0, std::ceil((maxZ - minZ) / kGridCell)));
        const auto cellOf = [](double v, double min, std::size_t n) {
            return static_cast<std::size_t>(
                js::min(static_cast<double>(n - 1), js::max(0.0, std::floor((v - min) / kGridCell))));
        };
        const auto forEachCell = [&](std::size_t t, auto fn) {
            const double* o = &road[t * 9];
            const std::size_t x0 = cellOf(least(o[0], o[3], o[6]), minX, columns);
            const std::size_t x1 = cellOf(most(o[0], o[3], o[6]), minX, columns);
            const std::size_t z0 = cellOf(least(o[2], o[5], o[8]), minZ, rows);
            const std::size_t z1 = cellOf(most(o[2], o[5], o[8]), minZ, rows);
            for (std::size_t cz = z0; cz <= z1; cz++)
                for (std::size_t cx = x0; cx <= x1; cx++)
                    fn(cz * columns + cx);
        };
        starts.assign(columns * rows + 1, 0);
        for (std::size_t t = 0; t < count; t++)
            forEachCell(t, [&](std::size_t cell) { starts[cell + 1]++; });
        for (std::size_t c = 0; c < columns * rows; c++)
            starts[c + 1] += starts[c];
        items.resize(starts.back());
        std::vector<std::uint32_t> fill(starts.begin(), starts.end() - 1);
        for (std::size_t t = 0; t < count; t++)
            forEachCell(t, [&](std::size_t cell) { items[fill[cell]++] = static_cast<std::uint32_t>(t); });
    }
};

/// The bands a converted circuit lays either side of its lap
bool isBand(const std::string& name) {
    return name == "Track_Surface_Runoff" || name == "Track_Surface_Gravel" || name == "Track_Surface_Grass";
}

/// `clearOffroadOverRoad`: the bands' faces taken off the lap's road where they lie on it (another stretch's bands),
/// a face partly over it quartered until its pieces agree or are small
void clearOverRoad(GroundScene& scene) {
    constexpr double kOverRoad = 1.0;
    constexpr double kPiece = 0.25;
    const ThreeTree& tree = scene.tree;
    std::vector<std::size_t> bands;
    std::vector<double> road;
    const auto forEachTriangle = [&](std::size_t object, auto fn) {
        const Geometry& g = scene.geometries[*scene.geometryOf[object]];
        for (std::size_t i = 0; i + 2 < g.corners(); i += 3)
            fn(scene.world(object, g.corner(i)), scene.world(object, g.corner(i + 1)),
               scene.world(object, g.corner(i + 2)), g.corner(i), g.corner(i + 1), g.corner(i + 2));
    };
    tree.traverse([&](std::size_t at) {
        if (!scene.geometryOf[at])
            return;
        // A band's node may hold its mesh as a child (several parts)
        std::optional<std::size_t> node = at;
        while (node && *node != 0 && !isBand(tree.objects[*node].name) &&
               tree.objects[*node].name != "Track_Surface_Road")
            node = tree.objects[*node].parent;
        if (!node || *node == 0)
            return;
        if (isBand(tree.objects[*node].name)) {
            bands.push_back(at);
            return;
        }
        forEachTriangle(at, [&](const Vector3& p, const Vector3& q, const Vector3& r, auto...) {
            // Upward faces only
            const double ny = (q.z - p.z) * (r.x - p.x) - (q.x - p.x) * (r.z - p.z);
            const double length = js::hypot((q.y - p.y) * (r.z - p.z) - (q.z - p.z) * (r.y - p.y), ny,
                                            (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x));
            if (length < 1e-9 || std::abs(ny) / length < 0.5)
                return;
            road.insert(road.end(), {p.x, p.y, p.z, q.x, q.y, q.z, r.x, r.y, r.z});
        });
    });
    if (road.empty() || bands.empty())
        return;

    double maxX = -kInfinity, maxZ = -kInfinity;
    for (std::size_t i = 0; i < road.size(); i += 3) {
        maxX = js::max(maxX, road[i]);
        maxZ = js::max(maxZ, road[i + 2]);
    }
    const RoadGrid grid(road, maxX, maxZ);
    const auto onRoad = [&](double x, double y, double z) {
        const double fx = (x - grid.minX) / kGridCell;
        const double fz = (z - grid.minZ) / kGridCell;
        if (fx < 0.0 || fz < 0.0 || fx >= static_cast<double>(grid.columns) || fz >= static_cast<double>(grid.rows))
            return false;
        const auto cell = static_cast<std::size_t>(std::floor(fz)) * grid.columns + static_cast<std::size_t>(std::floor(fx));
        for (std::uint32_t k = grid.starts[cell]; k < grid.starts[cell + 1]; k++) {
            const double* o = &road[grid.items[k] * 9];
            const double v0x = o[3] - o[0];
            const double v0z = o[5] - o[2];
            const double v1x = o[6] - o[0];
            const double v1z = o[8] - o[2];
            const double den = v0x * v1z - v1x * v0z;
            if (std::abs(den) < 1e-12)
                continue;
            const double px = x - o[0];
            const double pz = z - o[2];
            const double u = (px * v1z - v1x * pz) / den;
            const double v = (v0x * pz - px * v0z) / den;
            if (u < 0.0 || v < 0.0 || u + v > 1.0)
                continue;
            const double h = o[1] + u * (o[4] - o[1]) + v * (o[7] - o[1]);
            if (std::abs(h - y) <= kOverRoad)
                return true;
        }
        return false;
    };

    // A face as 3 corners of x, y, z, u, v
    using Corner = std::array<double, 5>;
    using Face = std::array<Corner, 3>;
    struct Vote {
        bool all, none, middle;
    };
    const auto votes = [&](const Face& f) {
        const double mx = (f[0][0] + f[1][0] + f[2][0]) / 3.0;
        const double my = (f[0][1] + f[1][1] + f[2][1]) / 3.0;
        const double mz = (f[0][2] + f[1][2] + f[2][2]) / 3.0;
        const bool middle = onRoad(mx, my, mz);
        int n = middle ? 1 : 0;
        for (std::size_t k = 0; k < 3; k++) {
            const Corner& p = f[k];
            const Corner& q = f[(k + 1) % 3];
            if (onRoad(p[0] + 0.1 * (mx - p[0]), p[1] + 0.1 * (my - p[1]), p[2] + 0.1 * (mz - p[2])))
                n++;
            const double sx = (p[0] + q[0]) / 2.0;
            const double sy = (p[1] + q[1]) / 2.0;
            const double sz = (p[2] + q[2]) / 2.0;
            if (onRoad(sx + 0.1 * (mx - sx), sy + 0.1 * (my - sy), sz + 0.1 * (mz - sz)))
                n++;
        }
        return Vote{n == 7, n == 0, middle};
    };
    const auto mid = [](const Corner& p, const Corner& q) {
        Corner out;
        for (std::size_t k = 0; k < 5; k++)
            out[k] = (p[k] + q[k]) / 2.0;
        return out;
    };
    const auto areaXZ = [](const Face& f) {
        return std::abs((f[1][0] - f[0][0]) * (f[2][2] - f[0][2]) - (f[2][0] - f[0][0]) * (f[1][2] - f[0][2])) / 2.0;
    };
    const auto longestSide = [](const Face& f) {
        return most(js::hypot(f[1][0] - f[0][0], f[1][2] - f[0][2]), js::hypot(f[2][0] - f[1][0], f[2][2] - f[1][2]),
                       js::hypot(f[0][0] - f[2][0], f[0][2] - f[2][2]));
    };

    for (const std::size_t band : bands) {
        const Geometry& g = scene.geometries[*scene.geometryOf[band]];
        std::vector<Face> kept;
        double dropped = 0.0;
        forEachTriangle(band, [&](const Vector3& p, const Vector3& q, const Vector3& r, std::uint32_t i0, std::uint32_t i1,
                                  std::uint32_t i2) {
            const auto corner = [&](const Vector3& v, std::uint32_t i) {
                return Corner{v.x, v.y, v.z, g.texture[i][0], g.texture[i][1]};
            };
            std::vector<Face> todo{{corner(p, i0), corner(q, i1), corner(r, i2)}};
            for (int depth = 0; depth <= 12 && !todo.empty(); depth++) {
                std::vector<Face> next;
                for (const Face& f : todo) {
                    const Vote vote = votes(f);
                    const bool last = depth == 12 || longestSide(f) < kPiece;
                    if (vote.none || (last && !vote.all && !vote.middle)) {
                        kept.push_back(f);
                    } else if (vote.all || last) {
                        dropped += areaXZ(f);
                    } else {
                        const Corner ab = mid(f[0], f[1]);
                        const Corner bc = mid(f[1], f[2]);
                        const Corner ca = mid(f[2], f[0]);
                        next.push_back({f[0], ab, ca});
                        next.push_back({ab, f[1], bc});
                        next.push_back({ca, bc, f[2]});
                        next.push_back({ab, bc, ca});
                    }
                }
                todo = std::move(next);
            }
        });
        if (dropped == 0.0)
            continue;
        // Rebuilt without an index, in the mesh's own space, for this object alone
        const Matrix toLocal = inverted(tree.objects[band].world);
        Geometry out;
        out.indices.reset();
        for (const Face& f : kept)
            for (const Corner& c : f) {
                const Vector3 v = transformed({c[0], c[1], c[2]}, toLocal);
                out.positions.push_back({static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)});
                out.texture.push_back({static_cast<float>(c[3]), static_cast<float>(c[4])});
            }
        scene.geometries.push_back(std::move(out));
        scene.geometryOf[band] = scene.geometries.size() - 1;
    }
}

GroundLayer layerOf(const GroundScene& scene, std::size_t source, bool roadCollider) {
    const ThreeTree& tree = scene.tree;
    const ThreeObject& object = tree.objects[source];
    const Json& userData = object.userData;
    GroundLayer layer;
    layer.name = object.name;
    layer.surface = surfaceOf(userData);
    layer.grip = numberOf(userData, "grip");
    layer.highest = numberOf(userData, "maxRiseM");
    layer.textureLength = numberOf(userData, "uvScaleM").value_or(6.0);
    layer.coarseRoad = roadCollider;
    layer.overrides = isTrue(userData, "overrideGround");
    layer.fallback = isTrue(userData, "fallbackGround");
    tree.traverse(source, [&](std::size_t at) {
        if (!scene.geometryOf[at])
            return;
        const Geometry& g = scene.geometries[*scene.geometryOf[at]];
        for (std::size_t i = 0; i + 2 < g.corners(); i += 3)
            for (std::size_t k = 0; k < 3; k++) {
                const std::uint32_t c = g.corner(i + k);
                layer.corners.push_back(scene.world(at, c));
                layer.texture.push_back(g.texture[c]);
            }
    });
    return layer;
}

} // namespace

std::optional<std::vector<GroundLayer>> modelGroundLayers(const Model& model, bool fitted, bool scanRunoff,
                                                          bool ownGround) {
    GroundScene scene(model);
    const ThreeTree& tree = scene.tree;
    if (std::ranges::none_of(tree.objects, [](const ThreeObject& o) { return o.name == kRoadCollider; }))
        return std::nullopt;
    if (fitted) {
        conform(scene, scanRunoff);
        // After the fitting: the pieces kept of a face split here lie in its fitted plane
        if (!ownGround)
            clearOverRoad(scene);
    }
    std::optional<std::size_t> road;
    std::vector<std::size_t> sources;
    tree.traverse([&](std::size_t at) {
        const ThreeObject& object = tree.objects[at];
        if (object.name == kRoadCollider)
            road = at;
        else if (surfaceOf(object.userData) && !jsTruthy(object.userData, "collider"))
            sources.push_back(at);
    });
    std::vector<GroundLayer> layers;
    layers.push_back(layerOf(scene, *road, true));
    for (const std::size_t source : sources)
        layers.push_back(layerOf(scene, source, false));
    return layers;
}

} // namespace lcd
