#include "content/seam_fill.hpp"

#include "content/stored_number.hpp"
#include "content/three_tree.hpp"
#include "core/jsmath.hpp"
#include "core/matrix.hpp"
#include "core/vector3.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// How far out from the asphalt's edge a strip reaches (m), in steps: most gaps are under 5 cm, a few tens of cm
constexpr std::array<double, 4> kFillSteps{0.0, 0.02, 0.08, 0.3};
constexpr double kFillWidth = 0.3;
constexpr std::size_t kSteps = kFillSteps.size();
/// The asphalt lies flat: this share of its area faces up within this much (`normal.y`)
constexpr double kFlatShare = 0.9;
constexpr double kFlatNormalY = 0.9;
/// Where the surface beside an edge meets it, there is nothing to fill: there from `kMeetFirst` out to `kMeetLast` (m),
/// no more than `kMeetAbove` over the edge and no more than `kMeetBelow` under it
constexpr double kMeetFirst = 0.003;
constexpr double kMeetLast = 0.02;
constexpr double kMeetAbove = 0.002;
constexpr double kMeetBelow = 0.02;
/// Longest piece of an edge a strip follows straight (m)
constexpr double kPiece = 2.0;
/// The steps across a strip where the surface it is drawn as is looked for, in turn
constexpr std::array<std::size_t, 3> kHostSteps{2, 3, 1};
/// A strip starts this far under the asphalt's edge (m), and stays this far under any surface over it
constexpr double kFillDrop = 0.005;
constexpr double kFillUnder = 0.01;
/// The surface beside an edge is looked for this far under and over it (m)
constexpr double kSearchBelow = 1.0;
constexpr double kSearchAbove = 0.5;
/// Grid cells for the lap's reach and for the surface lookup (m)
constexpr double kLapCell = 8.0;
constexpr double kCell = 2.0;
/// Numbers per triangle in a cell's list: surface, triangle, its 9 world corner coordinates
constexpr std::size_t kStride = 11;

constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr Matrix kIdentity{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};

/// Three.js's Matrix3, column by column
using Matrix3 = std::array<double, 9>;

/// `Matrix3.getNormalMatrix`: the upper 3×3 of `m`, inverted (all zeros when it can't be) and transposed
Matrix3 normalMatrix(const Matrix& m) {
    const double n11 = m[0], n21 = m[1], n31 = m[2];
    const double n12 = m[4], n22 = m[5], n32 = m[6];
    const double n13 = m[8], n23 = m[9], n33 = m[10];
    const double t11 = n33 * n22 - n32 * n23;
    const double t12 = n32 * n13 - n33 * n12;
    const double t13 = n23 * n12 - n22 * n13;
    const double det = n11 * t11 + n21 * t12 + n31 * t13;
    if (det == 0.0)
        return {};
    const double detInv = 1.0 / det;
    const Matrix3 inverse{t11 * detInv,
                          (n31 * n23 - n33 * n21) * detInv,
                          (n32 * n21 - n31 * n22) * detInv,
                          t12 * detInv,
                          (n33 * n11 - n31 * n13) * detInv,
                          (n31 * n12 - n32 * n11) * detInv,
                          t13 * detInv,
                          (n21 * n13 - n23 * n11) * detInv,
                          (n22 * n11 - n21 * n12) * detInv};
    return {inverse[0], inverse[3], inverse[6], inverse[1], inverse[4], inverse[7], inverse[2], inverse[5], inverse[8]};
}

/// `Vector3.applyMatrix3`
Vector3 applied(const Vector3& v, const Matrix3& e) {
    return {e[0] * v.x + e[3] * v.y + e[6] * v.z, e[1] * v.x + e[4] * v.y + e[7] * v.z,
            e[2] * v.x + e[5] * v.y + e[8] * v.z};
}

/// The nearest value of `key` on the object or one of its parents below the root: one that is there, not null and
/// not false (`inheritedTag`)
const Json* tagged(const ThreeTree& tree, std::size_t object, const char* key) {
    for (std::optional<std::size_t> at = object; at && *at != 0; at = tree.objects[*at].parent) {
        const Json& data = tree.objects[*at].userData;
        if (const auto it = data.find(key); it != data.end() && !it->is_null() && *it != false)
            return &*it;
    }
    return nullptr;
}

/// A mesh object of the drawn model, and the part it draws
struct Surface {
    std::size_t object;
    const MeshPart* part;
};

/// A triangle of a surface: which, and its number
struct Host {
    std::size_t surface;
    std::size_t tri;
};

/// Barycentric weights of (x, z) in a triangle's ground plan, its corners at `i0`, `i1`, `i2` in world positions `w`,
/// outside it too. False when degenerate
bool barycentric(const std::vector<float>& w, std::size_t i0, std::size_t i1, std::size_t i2, double x, double z,
                 std::array<double, 3>& out) {
    const double v0x = static_cast<double>(w[i1]) - w[i0];
    const double v0z = static_cast<double>(w[i1 + 2]) - w[i0 + 2];
    const double v1x = static_cast<double>(w[i2]) - w[i0];
    const double v1z = static_cast<double>(w[i2 + 2]) - w[i0 + 2];
    const double den = v0x * v1z - v1x * v0z;
    if (std::abs(den) < 1e-12)
        return false;
    const double px = x - w[i0];
    const double pz = z - w[i0 + 2];
    const double u = (px * v1z - v1x * pz) / den;
    const double v = (v0x * pz - px * v0z) / den;
    out = {1 - u - v, u, v};
    return true;
}

/// Whether at least `kFlatShare` of a part's area faces up within `kFlatNormalY` (its world corners `w`)
bool liesFlat(const MeshPart& part, const std::vector<float>& w) {
    double all = 0.0;
    double flat = 0.0;
    const std::vector<std::uint32_t>& index = part.indices;
    for (std::size_t t = 0; t + 2 < index.size(); t += 3) {
        const std::size_t i0 = index[t] * std::size_t{3};
        const std::size_t i1 = index[t + 1] * std::size_t{3};
        const std::size_t i2 = index[t + 2] * std::size_t{3};
        const double ax = static_cast<double>(w[i1]) - w[i0];
        const double ay = static_cast<double>(w[i1 + 1]) - w[i0 + 1];
        const double az = static_cast<double>(w[i1 + 2]) - w[i0 + 2];
        const double bx = static_cast<double>(w[i2]) - w[i0];
        const double by = static_cast<double>(w[i2 + 1]) - w[i0 + 1];
        const double bz = static_cast<double>(w[i2 + 2]) - w[i0 + 2];
        const double ny = az * bx - ax * bz;
        const double area = js::hypot(ay * bz - az * by, ny, ax * by - ay * bx);
        all += area;
        if (std::abs(ny) >= kFlatNormalY * area)
            flat += area;
    }
    return all > 0 && flat >= kFlatShare * all;
}

/// The strips drawn as one surface: its normals, picture places and colours carried on from its triangle to
/// the strip's corners, positions in its `Track_Model`'s space
class StripBuilder {
public:
    StripBuilder(const ThreeTree& tree, const Surface& host, std::size_t model, const std::vector<float>& world)
        : tree_(tree), host_(host), model_(model), world_(world), toModel_(inverted(tree.objects[model].world)),
          normalToModel_(normalMatrix(multiply(toModel_, tree.objects[host.object].world))) {}

    /// A point's row of vertices across the strip, drawn as the surface's triangle `corners`: its first
    std::uint32_t row(std::size_t point, const std::array<float, kSteps * 3>& pts,
                      const std::array<std::uint32_t, 3>& corners) {
        if (const auto known = rows_.find(point); known != rows_.end())
            return known->second;
        const auto first = static_cast<std::uint32_t>(positions_.size() / 3);
        rows_.emplace(point, first);
        const MeshPart& part = *host_.part;
        const auto [c0, c1, c2] = corners;
        std::array<double, 3> w{};
        for (std::size_t k = 0; k < pts.size(); k += 3) {
            const double x = pts[k];
            const double z = pts[k + 2];
            const Vector3 p = transformed({x, pts[k + 1], z}, toModel_);
            positions_.insert(positions_.end(), {p.x, p.y, p.z});
            if (!barycentric(world_, c0 * std::size_t{3}, c1 * std::size_t{3}, c2 * std::size_t{3}, x, z, w))
                w.fill(1.0 / 3.0);
            const auto normal = [&](std::uint32_t c, std::size_t axis) {
                return storedValue(part.vertices[c].normal[axis], part.normalType, part.normalNormalized);
            };
            Vector3 n{normal(c0, 0) * w[0] + normal(c1, 0) * w[1] + normal(c2, 0) * w[2],
                      normal(c0, 1) * w[0] + normal(c1, 1) * w[1] + normal(c2, 1) * w[2],
                      normal(c0, 2) * w[0] + normal(c1, 2) * w[1] + normal(c2, 2) * w[2]};
            n = normalized(applied(n, normalToModel_));
            normals_.insert(normals_.end(), {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)});
            for (std::size_t axis = 0; axis < 2; axis++) {
                if (part.uvType == 0)
                    break;
                const auto uv = [&](std::uint32_t c) {
                    return storedValue(part.vertices[c].uv[axis], part.uvType, part.uvNormalized);
                };
                uvs_.push_back(static_cast<float>(uv(c0) * w[0] + uv(c1) * w[1] + uv(c2) * w[2]));
            }
            if (!part.colours.empty()) {
                VertexColour& colour = colours_.emplace_back();
                for (std::size_t c = 0; c < colour.size(); c++)
                    colour[c] = storedShare((part.colours[c0][c] * w[0] + part.colours[c1][c] * w[1] +
                                             part.colours[c2][c] * w[2]) /
                                            65535.0);
            }
        }
        return first;
    }

    /// The quads between two rows, facing up; a corner a row folds onto itself drops out
    void join(std::uint32_t ra, std::uint32_t rb, bool up) {
        for (std::uint32_t k = 0; k + 1 < kSteps; k++) {
            const std::uint32_t a0 = ra + k;
            const std::uint32_t a1 = ra + k + 1;
            const std::uint32_t b0 = rb + k;
            const std::uint32_t b1 = rb + k + 1;
            if (up) {
                triangle(a0, b0, b1);
                triangle(a0, b1, a1);
            } else {
                triangle(a0, b1, b0);
                triangle(a0, a1, b1);
            }
        }
    }

    /// Its mesh under its `Track_Model`, if it has any vertices
    void attach(Model& model) const {
        if (positions_.empty())
            return;
        const MeshPart& host = *host_.part;
        MeshPart part;
        const std::size_t count = positions_.size() / 3;
        part.vertices.resize(count);
        for (std::size_t i = 0; i < count; i++) {
            Vertex& v = part.vertices[i];
            v.position = {static_cast<float>(positions_[i * 3]), static_cast<float>(positions_[i * 3 + 1]),
                          static_cast<float>(positions_[i * 3 + 2])};
            v.normal = {normals_[i * 3], normals_[i * 3 + 1], normals_[i * 3 + 2]};
            v.uv = host.uvType != 0 ? std::array<float, 2>{uvs_[i * 2], uvs_[i * 2 + 1]} : std::array<float, 2>{};
        }
        part.colours = colours_;
        part.indices = indices_;
        part.material = host.material;
        part.geometry = "seamFill:" + std::to_string(model.meshes.size());
        part.uvType = host.uvType != 0 ? 5126 : 0;
        const ThreeObject& object = tree_.objects[host_.object];
        const std::string name = (object.name.empty() ? std::string("surface") : object.name) + "_seam_fill";
        Mesh mesh;
        mesh.name = name;
        mesh.parts.push_back(std::move(part));
        model.meshes.push_back(std::move(mesh));

        Json extras{{"seamFill", true}, {"onGround", true}};
        if (jsTruthy(object.userData, "materialName"))
            extras["materialName"] = object.userData["materialName"];
        Node node;
        node.name = name;
        node.local = kIdentity;
        node.mesh = model.meshes.size() - 1;
        node.extras = extras.dump();
        node.parent = tree_.objects[model_].node;
        model.nodes.push_back(std::move(node));
        if (const auto parent = tree_.objects[model_].node)
            model.nodes[*parent].children.push_back(model.nodes.size() - 1);
        else
            model.roots.push_back(model.nodes.size() - 1);
    }

private:
    /// A triangle, if it has an area and faces up, as the 32-bit positions the GPU draws
    void triangle(std::uint32_t i0, std::uint32_t i1, std::uint32_t i2) {
        const auto f = [&](std::uint32_t i, std::size_t c) { return static_cast<double>(static_cast<float>(positions_[i * 3 + c])); };
        const double ex = f(i1, 0) - f(i0, 0);
        const double ez = f(i1, 2) - f(i0, 2);
        const double fx = f(i2, 0) - f(i0, 0);
        const double fz = f(i2, 2) - f(i0, 2);
        if (ez * fx - ex * fz > 1e-8)
            indices_.insert(indices_.end(), {i0, i1, i2});
    }

    const ThreeTree& tree_;
    Surface host_;
    std::size_t model_;
    const std::vector<float>& world_;
    Matrix toModel_;
    Matrix3 normalToModel_;
    std::vector<double> positions_;
    std::vector<float> normals_;
    std::vector<float> uvs_;
    /// None if the surface has none
    std::vector<VertexColour> colours_;
    std::vector<std::uint32_t> indices_;
    std::unordered_map<std::size_t, std::uint32_t> rows_;
};

} // namespace

int fillRoadSeams(Model& model, const std::vector<std::string>& roadMaterials,
                  const std::optional<std::vector<LapReach>>& lap) {
    const std::set<std::string> road(roadMaterials.begin(), roadMaterials.end());
    if (road.empty())
        return 0;
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    std::vector<std::size_t> models;
    tree.traverse([&](std::size_t o) {
        if (tree.objects[o].name == "Track_Model")
            models.push_back(o);
    });
    if (models.empty())
        return 0;

    const auto materialOf = [&](const MeshPart& part) {
        return part.material ? &model.materials[*part.material] : nullptr;
    };
    // Every surface that can be drawn beside an edge or hide a strip: not decals, grooves or other see-through layers,
    // and not what moves
    std::vector<Surface> meshes;
    for (const std::size_t top : models)
        tree.traverse(top, [&](std::size_t o) {
            const ThreeObject& object = tree.objects[o];
            if (!object.mesh || jsTruthy(object.userData, "seamFill"))
                return;
            const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
            if (tagged(tree, o, "decal") || tagged(tree, o, "groove") || part.drifting)
                return;
            // Blended or cut out, as the file sets it (`seeThrough`)
            const Json& data = object.userData;
            const bool modeSaid = data.contains("alphaMode") && data["alphaMode"].is_string() &&
                                  (data["alphaMode"] == "MASK" || data["alphaMode"] == "BLEND");
            const Material* material = materialOf(part);
            const bool seeThrough = modeSaid || (material && (material->alphaMode == AlphaMode::Blend ||
                                                              (material->alphaMode == AlphaMode::Mask && material->alphaCutoff > 0)));
            if (seeThrough)
                return;
            meshes.push_back({o, &part});
        });

    std::unordered_map<std::size_t, std::vector<float>> world;
    const auto worldOf = [&](const Surface& m) -> const std::vector<float>& {
        if (const auto known = world.find(m.object); known != world.end())
            return known->second;
        const MeshPart& part = *m.part;
        const Matrix& e = tree.objects[m.object].world;
        std::vector<float> w(part.vertices.size() * 3);
        // Already in the world: read as it is
        if (part.positionType == 5126 && !part.positionNormalized && e == kIdentity) {
            for (std::size_t i = 0; i < part.vertices.size(); i++)
                for (std::size_t c = 0; c < 3; c++)
                    w[i * 3 + c] = part.vertices[i].position[c];
        } else {
            for (std::size_t i = 0; i < part.vertices.size(); i++) {
                const auto& p = part.vertices[i].position;
                const double x = storedValue(p[0], part.positionType, part.positionNormalized);
                const double y = storedValue(p[1], part.positionType, part.positionNormalized);
                const double z = storedValue(p[2], part.positionType, part.positionNormalized);
                w[i * 3] = static_cast<float>(e[0] * x + e[4] * y + e[8] * z + e[12]);
                w[i * 3 + 1] = static_cast<float>(e[1] * x + e[5] * y + e[9] * z + e[13]);
                w[i * 3 + 2] = static_cast<float>(e[2] * x + e[6] * y + e[10] * z + e[14]);
            }
        }
        return world.emplace(m.object, std::move(w)).first->second;
    };
    const auto materialNameOf = [&](const Surface& m) {
        const Material* material = materialOf(*m.part);
        if (material && !material->name.empty())
            return material->name;
        const Json& data = tree.objects[m.object].userData;
        if (jsTruthy(data, "materialName"))
            return data["materialName"].is_string() ? data["materialName"].get<std::string>() : data["materialName"].dump();
        return std::string();
    };

    // The asphalt's outer edges: the edges only one of its triangles uses, the road meshes welded together by
    // position (to the millimetre across the ground)
    std::unordered_map<double, std::int32_t> weld;
    std::vector<double> welded;
    const auto idOf = [&](double x, double y, double z) {
        const double key = (js::round(x * 1000) + 33554432.0) * 67108864.0 + (js::round(z * 1000) + 33554432.0);
        const auto [at, fresh] = weld.try_emplace(key, static_cast<std::int32_t>(welded.size() / 3));
        if (fresh)
            welded.insert(welded.end(), {x, y, z});
        return at->second;
    };
    // Within reach of the lap, on a coarse grid
    std::unordered_set<double> lapCells;
    for (const LapReach& p : lap ? *lap : std::vector<LapReach>{}) {
        const double r = std::ceil(p.reach / kLapCell);
        const double cx = std::floor(p.x / kLapCell);
        const double cz = std::floor(p.z / kLapCell);
        for (double dz = -r; dz <= r; dz++)
            for (double dx = -r; dx <= r; dx++) {
                const double ex = js::max(0.0, std::abs(dx) - 1);
                const double ez = js::max(0.0, std::abs(dz) - 1);
                if (ex * ex + ez * ez <= r * r)
                    lapCells.insert((cx + dx + 32768) * 65536 + (cz + dz + 32768));
            }
    }
    const auto nearLap = [&](double x, double z) {
        return !lap ||
               lapCells.contains((std::floor(x / kLapCell) + 32768) * 65536 + (std::floor(z / kLapCell) + 32768));
    };
    // The asphalt: the road materials' meshes that lie flat, not a stand in a road material
    std::vector<Surface> asphalt;
    for (const Surface& m : meshes)
        if (road.contains(materialNameOf(m)) && !tagged(tree, m.object, "keepShape") && liesFlat(*m.part, worldOf(m)))
            asphalt.push_back(m);
    // Every triangle's corners as welded vertices, those near the lap
    std::vector<std::int32_t> tris;
    for (const Surface& m : asphalt) {
        const std::vector<float>& w = worldOf(m);
        const std::vector<std::uint32_t>& index = m.part->indices;
        std::vector<std::int32_t> ids(w.size() / 3, -1);
        const auto id = [&](std::uint32_t i) {
            if (ids[i] < 0)
                ids[i] = idOf(w[i * 3], w[i * 3 + 1], w[i * 3 + 2]);
            return ids[i];
        };
        for (std::size_t t = 0; t + 2 < index.size(); t += 3) {
            const std::uint32_t a0 = index[t];
            const std::uint32_t a1 = index[t + 1];
            const std::uint32_t a2 = index[t + 2];
            if (lap && !nearLap(w[a0 * 3], w[a0 * 3 + 2]) && !nearLap(w[a1 * 3], w[a1 * 3 + 2]) &&
                !nearLap(w[a2 * 3], w[a2 * 3 + 2]))
                continue;
            const std::int32_t v0 = id(a0);
            const std::int32_t v1 = id(a1);
            const std::int32_t v2 = id(a2);
            if (v0 == v1 || v1 == v2 || v2 == v0)
                continue;
            tris.insert(tris.end(), {v0, v1, v2});
        }
    }
    // Each edge listed under its lower vertex: an edge listed once is an outer edge
    const std::size_t vertexCount = welded.size() / 3;
    const std::size_t triCorners = tris.size();
    std::vector<std::int32_t> start(vertexCount + 1, 0);
    const auto next = [](std::size_t k) { return k % 3 == 2 ? k - 2 : k + 1; };
    for (std::size_t k = 0; k < triCorners; k++)
        start[static_cast<std::size_t>(std::min(tris[k], tris[next(k)])) + 1]++;
    for (std::size_t v = 0; v < vertexCount; v++)
        start[v + 1] += start[v];
    std::vector<std::int32_t> fill(start.begin(), start.begin() + static_cast<std::ptrdiff_t>(vertexCount));
    std::vector<std::int32_t> other(triCorners);
    std::vector<std::size_t> edgeAt(triCorners);
    for (std::size_t k = 0; k < triCorners; k++) {
        const std::int32_t a = tris[k];
        const std::int32_t b = tris[next(k)];
        const auto slot = static_cast<std::size_t>(fill[static_cast<std::size_t>(std::min(a, b))]++);
        other[slot] = std::max(a, b);
        edgeAt[slot] = k;
    }
    // Per outer edge: its first and second vertex and its triangle's third
    std::vector<std::array<std::int32_t, 3>> edges;
    for (std::size_t v = 0; v < vertexCount; v++)
        for (auto i = static_cast<std::size_t>(start[v]); i < static_cast<std::size_t>(start[v + 1]); i++) {
            int n = 0;
            for (auto j = static_cast<std::size_t>(start[v]); j < static_cast<std::size_t>(start[v + 1]); j++)
                n += other[j] == other[i] ? 1 : 0;
            if (n != 1)
                continue;
            const std::size_t k = edgeAt[i];
            const std::size_t base = k - k % 3;
            edges.push_back({tris[k], tris[next(k)], tris[base + (k % 3 + 2) % 3]});
        }
    const auto at = [&](std::int32_t v, std::size_t c) { return welded[static_cast<std::size_t>(v) * 3 + c]; };
    // Each outer vertex's way out: the average of its edges' outward directions across the ground
    std::unordered_map<std::int32_t, std::array<double, 2>> out;
    std::vector<std::pair<std::int32_t, std::int32_t>> outer;
    for (const auto& [a, b, c] : edges) {
        if (!nearLap((at(a, 0) + at(b, 0)) / 2, (at(a, 2) + at(b, 2)) / 2))
            continue;
        double nx = at(b, 2) - at(a, 2);
        double nz = at(a, 0) - at(b, 0);
        const double len = js::hypot(nx, nz);
        if (!(len > 1e-6))
            continue;
        nx /= len;
        nz /= len;
        // Away from the triangle's third corner
        if (nx * (at(c, 0) - at(a, 0)) + nz * (at(c, 2) - at(a, 2)) > 0) {
            nx = -nx;
            nz = -nz;
        }
        for (const std::int32_t v : {a, b}) {
            const auto [o, fresh] = out.try_emplace(v, std::array<double, 2>{nx, nz});
            if (!fresh) {
                o->second[0] += nx;
                o->second[1] += nz;
            }
        }
        outer.emplace_back(a, b);
    }
    if (outer.empty())
        return 0;
    for (auto& [v, o] : out) {
        double len = js::hypot(o[0], o[1]);
        if (!(len != 0.0) || std::isnan(len))
            len = 1.0;
        o[0] /= len;
        o[1] /= len;
    }
    // The edges cut into pieces of at most `kPiece`: each point as x, y, z and its way out (x, z); a vertex's point
    // shared by its two edges
    std::vector<double> points;
    std::vector<std::pair<std::size_t, std::size_t>> pieces;
    std::unordered_map<std::int32_t, std::size_t> pointOf;
    const auto vertexPoint = [&](std::int32_t v) {
        if (const auto known = pointOf.find(v); known != pointOf.end())
            return known->second;
        const std::size_t i = points.size() / 5;
        const auto& o = out.at(v);
        points.insert(points.end(), {at(v, 0), at(v, 1), at(v, 2), o[0], o[1]});
        pointOf.emplace(v, i);
        return i;
    };
    for (const auto& [a, b] : outer) {
        const std::size_t ia = vertexPoint(a);
        const std::size_t ib = vertexPoint(b);
        const double n = js::max(1.0, std::ceil(js::hypot(at(b, 0) - at(a, 0), at(b, 2) - at(a, 2)) / kPiece));
        std::size_t prev = ia;
        for (double k = 1; k <= n; k++) {
            std::size_t following = ib;
            if (k < n) {
                const double t = k / n;
                const auto lerp = [&](std::size_t o) { return points[ia * 5 + o] + (points[ib * 5 + o] - points[ia * 5 + o]) * t; };
                const double ox = lerp(3);
                const double oz = lerp(4);
                double len = js::hypot(ox, oz);
                if (!(len != 0.0) || std::isnan(len))
                    len = 1.0;
                following = points.size() / 5;
                points.insert(points.end(), {lerp(0), lerp(1), lerp(2), ox / len, oz / len});
            }
            pieces.emplace_back(prev, following);
            prev = following;
        }
    }

    // The cells (a grid over the edges) the strips cover
    double minX = kInfinity;
    double maxX = -kInfinity;
    double minZ = kInfinity;
    double maxZ = -kInfinity;
    for (std::size_t i = 0; i < points.size(); i += 5) {
        minX = js::min(minX, points[i]);
        maxX = js::max(maxX, points[i]);
        minZ = js::min(minZ, points[i + 2]);
        maxZ = js::max(maxZ, points[i + 2]);
    }
    minX -= 2 * kCell;
    minZ -= 2 * kCell;
    const double nx = std::floor((maxX + 2 * kCell - minX) / kCell) + 1;
    const double nz = std::floor((maxZ + 2 * kCell - minZ) / kCell) + 1;
    const auto cellOf = [&](double x, double z) -> double {
        const double cx = std::floor((x - minX) / kCell);
        const double cz = std::floor((z - minZ) / kCell);
        return cx >= 0 && cx < nx && cz >= 0 && cz < nz ? cz * nx + cx : -1;
    };
    const auto cells = static_cast<std::size_t>(nx * nz);
    std::vector<std::uint8_t> wanted(cells, 0);
    for (std::size_t i = 0; i < points.size(); i += 5)
        for (const double s : {0.0, 0.5, 1.0}) {
            const double c = cellOf(points[i] + points[i + 3] * kFillWidth * s, points[i + 2] + points[i + 4] * kFillWidth * s);
            if (c >= 0)
                wanted[static_cast<std::size_t>(c)] = 1;
        }
    // The wanted cells and their neighbours
    std::vector<std::uint8_t> near(cells, 0);
    const auto columns = static_cast<std::int64_t>(nx);
    const auto rows = static_cast<std::int64_t>(nz);
    for (std::int64_t cz = 0; cz < rows; cz++)
        for (std::int64_t cx = 0; cx < columns; cx++) {
            if (!wanted[static_cast<std::size_t>(cz * columns + cx)])
                continue;
            for (std::int64_t dz = -1; dz <= 1; dz++)
                for (std::int64_t dx = -1; dx <= 1; dx++) {
                    const std::int64_t x = cx + dx;
                    const std::int64_t z = cz + dz;
                    if (x >= 0 && x < columns && z >= 0 && z < rows)
                        near[static_cast<std::size_t>(z * columns + x)] = 1;
                }
        }
    // Every surface's triangles in those cells, each as its surface, its number and its world corners
    std::unordered_map<std::size_t, std::vector<double>> lists;
    for (std::size_t mi = 0; mi < meshes.size(); mi++) {
        const Surface& m = meshes[mi];
        const MeshPart& part = *m.part;
        if (part.vertices.empty())
            continue;
        // Left out unless its box (`computeBoundingBox`, then into the world) reaches a cell near an edge
        Vector3 low{kInfinity, kInfinity, kInfinity};
        Vector3 high{-kInfinity, -kInfinity, -kInfinity};
        for (const Vertex& v : part.vertices) {
            const double x = storedValue(v.position[0], part.positionType, part.positionNormalized);
            const double y = storedValue(v.position[1], part.positionType, part.positionNormalized);
            const double z = storedValue(v.position[2], part.positionType, part.positionNormalized);
            low = {js::min(low.x, x), js::min(low.y, y), js::min(low.z, z)};
            high = {js::max(high.x, x), js::max(high.y, y), js::max(high.z, z)};
        }
        Vector3 boxLow{kInfinity, kInfinity, kInfinity};
        Vector3 boxHigh{-kInfinity, -kInfinity, -kInfinity};
        for (int corner = 0; corner < 8; corner++) {
            const Vector3 p = transformed({corner & 4 ? high.x : low.x, corner & 2 ? high.y : low.y, corner & 1 ? high.z : low.z},
                                          tree.objects[m.object].world);
            boxLow = {js::min(boxLow.x, p.x), js::min(boxLow.y, p.y), js::min(boxLow.z, p.z)};
            boxHigh = {js::max(boxHigh.x, p.x), js::max(boxHigh.y, p.y), js::max(boxHigh.z, p.z)};
        }
        const double bx0 = js::max(0.0, std::floor((boxLow.x - minX) / kCell));
        const double bx1 = js::min(nx - 1, std::floor((boxHigh.x - minX) / kCell));
        const double bz0 = js::max(0.0, std::floor((boxLow.z - minZ) / kCell));
        const double bz1 = js::min(nz - 1, std::floor((boxHigh.z - minZ) / kCell));
        bool reaches = false;
        for (double cz = bz0; cz <= bz1 && !reaches; cz++)
            for (double cx = bx0; cx <= bx1; cx++)
                if (near[static_cast<std::size_t>(cz * nx + cx)]) {
                    reaches = true;
                    break;
                }
        if (!reaches)
            continue;
        const std::vector<float>& w = worldOf(m);
        // Vertices in or next to a wanted cell; a triangle with none and no more than a cell across is left out
        std::vector<std::uint8_t> close(w.size() / 3);
        for (std::size_t i = 0; i < close.size(); i++) {
            const double c = cellOf(w[i * 3], w[i * 3 + 2]);
            close[i] = c >= 0 && near[static_cast<std::size_t>(c)] ? 1 : 0;
        }
        const std::vector<std::uint32_t>& index = part.indices;
        for (std::size_t t = 0; t + 2 < index.size(); t += 3) {
            const std::size_t a0 = index[t];
            const std::size_t a1 = index[t + 1];
            const std::size_t a2 = index[t + 2];
            const std::size_t i0 = a0 * 3;
            const std::size_t i1 = a1 * 3;
            const std::size_t i2 = a2 * 3;
            const auto d = [&](std::size_t i, std::size_t j) { return std::abs(static_cast<double>(w[i]) - w[j]); };
            if (!close[a0] && !close[a1] && !close[a2] && d(i0, i1) < kCell && d(i0, i2) < kCell &&
                d(i0 + 2, i1 + 2) < kCell && d(i0 + 2, i2 + 2) < kCell)
                continue;
            const auto min3 = [&](std::size_t c) { return js::min(js::min(w[i0 + c], w[i1 + c]), w[i2 + c]); };
            const auto max3 = [&](std::size_t c) { return js::max(js::max(w[i0 + c], w[i1 + c]), w[i2 + c]); };
            const double x0 = std::floor((min3(0) - minX) / kCell);
            const double x1 = std::floor((max3(0) - minX) / kCell);
            const double z0 = std::floor((min3(2) - minZ) / kCell);
            const double z1 = std::floor((max3(2) - minZ) / kCell);
            if (x1 < 0 || z1 < 0 || x0 >= nx || z0 >= nz)
                continue;
            for (double cz = js::max(0.0, z0); cz <= js::min(nz - 1, z1); cz++)
                for (double cx = js::max(0.0, x0); cx <= js::min(nx - 1, x1); cx++) {
                    const auto k = static_cast<std::size_t>(cz * nx + cx);
                    if (!wanted[k])
                        continue;
                    std::vector<double>& list = lists[k];
                    list.insert(list.end(), {static_cast<double>(mi), static_cast<double>(t / 3), w[i0], w[i0 + 1],
                                             w[i0 + 2], w[i1], w[i1 + 1], w[i1 + 2], w[i2], w[i2 + 1], w[i2 + 2]});
                }
        }
    }

    const auto cornersOf = [&](const Host& h) {
        const std::vector<std::uint32_t>& index = meshes[h.surface].part->indices;
        return std::array<std::uint32_t, 3>{index[h.tri * 3], index[h.tri * 3 + 1], index[h.tri * 3 + 2]};
    };
    /// The surfaces at (x, z) between `lo` and `hi`: the top one's height (-infinity: none), and the triangle of the
    /// one nearest `nearY` in height
    struct Look {
        double top = -kInfinity;
        std::optional<Host> host;
    };
    const auto lookAt = [&](double x, double z, double lo, double hi, double nearY) {
        Look look;
        const double c = cellOf(x, z);
        if (c < 0)
            return look;
        const auto found = lists.find(static_cast<std::size_t>(c));
        if (found == lists.end())
            return look;
        const std::vector<double>& list = found->second;
        double nearest = kInfinity;
        for (std::size_t k = 0; k < list.size(); k += kStride) {
            const double v0x = list[k + 5] - list[k + 2];
            const double v0z = list[k + 7] - list[k + 4];
            const double v1x = list[k + 8] - list[k + 2];
            const double v1z = list[k + 10] - list[k + 4];
            const double den = v0x * v1z - v1x * v0z;
            if (std::abs(den) < 1e-12)
                continue;
            const double px = x - list[k + 2];
            const double pz = z - list[k + 4];
            const double u = (px * v1z - v1x * pz) / den;
            const double v = (v0x * pz - px * v0z) / den;
            if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6)
                continue;
            const double y = list[k + 3] + u * (list[k + 6] - list[k + 3]) + v * (list[k + 9] - list[k + 3]);
            if (y < lo || y > hi)
                continue;
            if (y > look.top)
                look.top = y;
            const double gap = std::abs(y - nearY);
            if (gap < nearest) {
                nearest = gap;
                look.host = Host{static_cast<std::size_t>(list[k]), static_cast<std::size_t>(list[k + 1])};
            }
        }
        return look;
    };
    /// Whether the top surface meets an edge at height `y`: there, not over it nor far under it
    const auto meetsEdge = [](double top, double y) { return top <= y + kMeetAbove && top >= y - kMeetBelow; };

    /// Each point across the strip: its steps, the surface beside the edge that draws it, and whether that surface
    /// meets the edge (nothing to fill)
    struct Across {
        std::array<float, kSteps * 3> pts{};
        std::optional<Host> host;
        bool meets = false;
    };
    const auto acrossAt = [&](double x0, double ey, double z0, double ox, double oz) {
        Across a;
        std::array<std::optional<Host>, kSteps> hosts;
        a.meets = meetsEdge(lookAt(x0 + ox * kMeetFirst, z0 + oz * kMeetFirst, ey - kSearchBelow, ey + kSearchAbove, ey).top, ey);
        for (std::size_t k = 0; k < kSteps; k++) {
            const double d = kFillSteps[k];
            const double x = x0 + ox * d;
            const double z = z0 + oz * d;
            double y = ey - kFillDrop;
            if (d > 0) {
                const Look l = lookAt(x, z, ey - kSearchBelow, ey + kSearchAbove, ey);
                if (l.top > -kInfinity)
                    y = js::min(y, l.top - kFillUnder);
                hosts[k] = l.host;
                if (d <= kMeetLast && !meetsEdge(l.top, ey))
                    a.meets = false;
            }
            a.pts[k * 3] = static_cast<float>(x);
            a.pts[k * 3 + 1] = static_cast<float>(y);
            a.pts[k * 3 + 2] = static_cast<float>(z);
        }
        // Out past the last step with a surface (a drop, the model's end) the strip stops: no ledge over nothing
        std::size_t last = 0;
        for (std::size_t k = 0; k < kSteps; k++)
            if (hosts[k])
                last = k;
        for (std::size_t k = last + 1; k < kSteps; k++)
            for (std::size_t c = 0; c < 3; c++)
                a.pts[k * 3 + c] = a.pts[last * 3 + c];
        for (const std::size_t k : kHostSteps)
            if (!a.host)
                a.host = hosts[k];
        return a;
    };
    std::unordered_map<std::size_t, Across> across;
    const auto acrossOf = [&](std::size_t i) -> const Across& {
        if (const auto known = across.find(i); known != across.end())
            return known->second;
        return across.emplace(i, acrossAt(points[i * 5], points[i * 5 + 1], points[i * 5 + 2], points[i * 5 + 3], points[i * 5 + 4]))
            .first->second;
    };

    // A strip per piece, built into one mesh per surface it is drawn as; a point's row of vertices is shared by its
    // pieces in that mesh. Nothing where the surface beside meets the edge at both ends and halfway between
    std::vector<StripBuilder> builders;
    std::unordered_map<std::size_t, std::size_t> builderOf;
    int laid = 0;
    for (const auto& [ia, ib] : pieces) {
        const Across a = acrossOf(ia);
        const Across b = acrossOf(ib);
        if (a.meets && b.meets) {
            const auto half = [&](std::size_t o) { return (points[ia * 5 + o] + points[ib * 5 + o]) / 2; };
            double len = js::hypot(half(3), half(4));
            if (!(len != 0.0) || std::isnan(len))
                len = 1.0;
            if (acrossAt(half(0), half(1), half(2), half(3) / len, half(4) / len).meets)
                continue;
        }
        const std::optional<Host> host = a.host ? a.host : b.host;
        if (!host)
            continue;
        const Surface& hostMesh = meshes[host->surface];
        auto [known, fresh] = builderOf.try_emplace(hostMesh.object, builders.size());
        if (fresh) {
            // Its `Track_Model`: the nearest above it
            std::size_t trackModel = 0;
            for (std::optional<std::size_t> o = hostMesh.object; o && *o != 0; o = tree.objects[*o].parent)
                if (tree.objects[*o].name == "Track_Model") {
                    trackModel = *o;
                    break;
                }
            builders.emplace_back(tree, hostMesh, trackModel, world.at(hostMesh.object));
        }
        StripBuilder& builder = builders[known->second];
        // Each row as its own point's surface draws it, where that is the same mesh; else as this piece's
        const auto rowTri = [&](const std::optional<Host>& own) {
            return own && own->surface == host->surface ? *own : *host;
        };
        const std::uint32_t ra = builder.row(ia, a.pts, cornersOf(rowTri(a.host)));
        const std::uint32_t rb = builder.row(ib, b.pts, cornersOf(rowTri(b.host)));
        // Wound counter-clockwise seen from above
        const auto& pa = a.pts;
        const auto& pb = b.pts;
        const bool up = (static_cast<double>(pb[2]) - pa[2]) * (static_cast<double>(pa[3]) - pa[0]) -
                            (static_cast<double>(pb[0]) - pa[0]) * (static_cast<double>(pa[5]) - pa[2]) >=
                        0;
        builder.join(ra, rb, up);
        laid++;
    }
    for (const StripBuilder& builder : builders)
        builder.attach(model);
    return laid;
}

} // namespace lcd
