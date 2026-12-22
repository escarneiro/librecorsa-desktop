#include "content/visual_road.hpp"

#include "content/three_tree.hpp"
#include "core/jsmath.hpp"
#include "core/matrix.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// How far above or below the fitted ground a drawn vertex may be and still belong to the road (m)
constexpr double kFitWindow = 0.32;
/// Decals and grooves away from the asphalt sit this far above the ground (m)
constexpr double kOverlayLift = 0.002;
/// Within this of the asphalt's fitted vertices another layer moves as the asphalt did, blending out to the next (m)
constexpr double kCarryRadius = 2.0;
constexpr double kCarryFade = 4.0;
/// The asphalt carries its move to vertices within the fit window of its own height, plus this per metre away
constexpr double kCarrySlope = 0.5;
/// Paint over an asphalt triangle with an edge longer than this (m), within the gap of it, moves as the triangle did
constexpr double kSurfaceEdge = 4.0;
constexpr double kSurfaceGap = 0.1;
/// Cell of `SurfaceMoves`' grid (m)
constexpr double kSurfaceCell = 4.0;

constexpr double kInfinity = std::numeric_limits<double>::infinity();

struct CellHash {
    std::size_t operator()(const std::pair<double, double>& cell) const {
        return std::hash<double>()(cell.first) * 31u ^ std::hash<double>()(cell.second);
    }
};
template <typename T>
using Cells = std::unordered_map<std::pair<double, double>, std::vector<T>, CellHash>;

/// The nearest value of `key` on the object or one of its parents below the root: one that is there, not null and
/// not false (glTF node extras land on the node, and the meshes under it inherit nothing)
bool tagged(const ThreeTree& tree, std::size_t object, const char* key) {
    for (std::optional<std::size_t> at = object; at && *at != 0; at = tree.objects[*at].parent) {
        const Json& data = tree.objects[*at].userData;
        if (const auto it = data.find(key); it != data.end() && !it->is_null() && *it != false)
            return true;
    }
    return false;
}

/// A stored position number as Three.js reads it (`getX`): a whole number scaled back to a fraction in doubles, which
/// our 32-bit copy of it stands for exactly
double readStored(float value, const MeshPart& part) {
    if (part.positionType == 5126)
        return value;
    const bool signedType = part.positionType == 5120 || part.positionType == 5122;
    const double scale = part.positionType == 5120 ? 127.0 : part.positionType == 5121 ? 255.0
                         : part.positionType == 5122                                    ? 32767.0
                                                                                        : 65535.0;
    if (!part.positionNormalized)
        return value;
    const double whole = std::round(static_cast<double>(value) * scale) + 0.0; // as stored: no -0
    return signedType ? js::max(whole / scale, -1.0) : whole / scale;
}

/// A number written into the stored positions as Three.js writes it (`setXYZ`): rounded to a whole number when the
/// file keeps fractions so (`normalize`), then wrapped into the integer type as a typed array wraps it; given back as
/// read
float writeStored(double value, const MeshPart& part) {
    if (part.positionType == 5126)
        return static_cast<float>(value);
    const bool signedType = part.positionType == 5120 || part.positionType == 5122;
    const int bits = part.positionType == 5120 || part.positionType == 5121 ? 8 : 16;
    const double scale = bits == 8 ? (signedType ? 127.0 : 255.0) : (signedType ? 32767.0 : 65535.0);
    double whole = part.positionNormalized ? js::round(value * scale) : value;
    // ToInt16 and its kin: not a finite number is 0; the rest truncated and taken modulo 2^bits
    whole = std::isfinite(whole) ? std::trunc(whole) : 0.0;
    const double span = std::ldexp(1.0, bits);
    whole = std::fmod(whole, span);
    if (whole < 0.0)
        whole += span;
    if (signedType && whole >= span / 2.0)
        whole -= span;
    whole += 0.0; // a whole number keeps no sign: -0 is stored as 0
    if (!part.positionNormalized)
        return static_cast<float>(whole);
    return static_cast<float>(signedType ? js::max(whole / scale, -1.0) : whole / scale);
}

/// One drawn mesh part, as its first object draws it
struct Layer {
    std::size_t object;
    MeshPart* part;
    bool overlay;
    bool road;
    bool paint;
};

/// Its vertices in the world, as 32-bit numbers (`worldPositions`)
std::vector<float> worldPositions(const MeshPart& part, const Matrix& world) {
    std::vector<float> out;
    out.reserve(part.vertices.size() * 3);
    for (const Vertex& v : part.vertices) {
        const Vector3 p = transformed(
            {readStored(v.position[0], part), readStored(v.position[1], part), readStored(v.position[2], part)}, world);
        out.push_back(static_cast<float>(p.x));
        out.push_back(static_cast<float>(p.y));
        out.push_back(static_cast<float>(p.z));
    }
    return out;
}

/// The asphalt's large triangles as they lay before the fit, with each corner's move, in a grid over the ground
class SurfaceMoves {
public:
    void add(const MeshPart& part, const std::vector<float>& before, const std::vector<float>& after) {
        const std::vector<std::uint32_t>& index = part.indices;
        for (std::size_t t = 0; t + 2 < index.size(); t += 3) {
            const std::array<std::size_t, 3> corners{index[t], index[t + 1], index[t + 2]};
            double longest = 0.0;
            for (std::size_t k = 0; k < 3; k++) {
                const std::size_t i = corners[k] * 3;
                const std::size_t j = corners[(k + 1) % 3] * 3;
                longest = js::max(longest, js::hypot(static_cast<double>(before[i]) - before[j],
                                                     static_cast<double>(before[i + 2]) - before[j + 2]));
            }
            if (!(longest > kSurfaceEdge))
                continue;
            const std::size_t id = tris_.size() / 12;
            for (const std::size_t i : corners)
                for (std::size_t c = 0; c < 3; c++)
                    tris_.push_back(before[i * 3 + c]);
            for (const std::size_t i : corners)
                tris_.push_back(static_cast<double>(after[i * 3 + 1]) - before[i * 3 + 1]);
            double xs[3];
            double zs[3];
            for (std::size_t k = 0; k < 3; k++) {
                xs[k] = before[corners[k] * 3];
                zs[k] = before[corners[k] * 3 + 2];
            }
            const double x0 = std::floor(js::min(js::min(xs[0], xs[1]), xs[2]) / kSurfaceCell);
            const double x1 = std::floor(js::max(js::max(xs[0], xs[1]), xs[2]) / kSurfaceCell);
            const double z0 = std::floor(js::min(js::min(zs[0], zs[1]), zs[2]) / kSurfaceCell);
            const double z1 = std::floor(js::max(js::max(zs[0], zs[1]), zs[2]) / kSurfaceCell);
            for (double cz = z0; cz <= z1; cz++)
                for (double cx = x0; cx <= x1; cx++)
                    cells_[{cx, cz}].push_back(id);
        }
    }

    /// The move of the large asphalt triangle within the gap of (x, y, z), the nearest; none
    std::optional<double> moveAt(double x, double y, double z) const {
        const auto cell = cells_.find({std::floor(x / kSurfaceCell), std::floor(z / kSurfaceCell)});
        if (cell == cells_.end())
            return std::nullopt;
        const std::vector<double>& t = tris_;
        std::optional<double> best;
        double bestGap = kSurfaceGap;
        for (const std::size_t id : cell->second) {
            const std::size_t o = id * 12;
            const double v0x = t[o + 3] - t[o];
            const double v0z = t[o + 5] - t[o + 2];
            const double v1x = t[o + 6] - t[o];
            const double v1z = t[o + 8] - t[o + 2];
            const double den = v0x * v1z - v1x * v0z;
            if (std::abs(den) < 1e-12)
                continue;
            const double px = x - t[o];
            const double pz = z - t[o + 2];
            const double u = (px * v1z - v1x * pz) / den;
            const double w = (v0x * pz - px * v0z) / den;
            if (u < -1e-6 || w < -1e-6 || u + w > 1 + 1e-6)
                continue;
            const double ty = t[o + 1] + u * (t[o + 4] - t[o + 1]) + w * (t[o + 7] - t[o + 1]);
            const double gap = std::abs(y - ty);
            if (!(gap < bestGap))
                continue;
            bestGap = gap;
            best = t[o + 9] + u * (t[o + 10] - t[o + 9]) + w * (t[o + 11] - t[o + 9]);
        }
        return best;
    }

private:
    /// Per triangle: its 3 corners before the fit (x, y, z), then their 3 moves
    std::vector<double> tris_;
    Cells<std::size_t> cells_;
};

} // namespace

void fitVisualRoad(Model& model, MeshGround& ground, const std::vector<std::string>& roadMaterials) {
    const std::set<std::string> roadSet(roadMaterials.begin(), roadMaterials.end());
    const ThreeTree tree = threeTree(model, "CircuitTrack");
    // Every `Track_Model` there is (a venue's split model puts its shared scenery under the layout's own)
    std::vector<std::size_t> models;
    tree.traverse([&](std::size_t o) {
        if (tree.objects[o].name == "Track_Model")
            models.push_back(o);
    });
    if (models.empty())
        return;
    bool shaped = false;
    for (const std::size_t top : models)
        tree.traverse(top, [&](std::size_t o) { shaped = shaped || jsTruthy(tree.objects[o].userData, "keepShape"); });

    // One layer for each geometry, as Three.js shares it (`MeshPart::geometry`)
    std::set<std::string> seen;
    std::vector<Layer> layers;
    for (const std::size_t top : models)
        tree.traverse(top, [&](std::size_t o) {
            const ThreeObject& object = tree.objects[o];
            if (!object.mesh)
                return;
            MeshPart& part = model.meshes[*object.mesh].parts[object.part];
            if (seen.contains(part.geometry) || tagged(tree, o, "keepShape"))
                return;
            seen.insert(part.geometry);
            const Material* material = part.material ? &model.materials[*part.material] : nullptr;
            const bool overlay = tagged(tree, o, "decal") || tagged(tree, o, "groove");
            const Json extras = material ? extrasObject(material->extras) : Json::object();
            const bool paint = extras.contains("depthOffset") && extras["depthOffset"].is_number();
            const bool road = !overlay && roadSet.contains(material ? material->name : std::string());
            layers.push_back({o, &part, overlay, road, paint});
        });

    GroundHit hit;
    /// Moves a layer's vertices that the fit reaches; `place` gives a vertex's new height from its own and its ground's
    const auto fit = [&](const Layer& layer, const std::function<double(double, double, double, double)>& place) {
        const Matrix& world = tree.objects[layer.object].world;
        const bool underBase = !layer.overlay && shaped;
        std::optional<Matrix> toLocal;
        for (Vertex& vertex : layer.part->vertices) {
            const MeshPart& part = *layer.part;
            Vector3 v = transformed({readStored(vertex.position[0], part), readStored(vertex.position[1], part),
                                     readStored(vertex.position[2], part)},
                                    world);
            const bool found = underBase ? ground.withoutKerbs({v.x, v.z}, v.y + kFitWindow, hit)
                                         : ground.at({v.x, v.z}, v.y + kFitWindow, hit);
            if (!found || hit.surface == Surface::Grass || !(std::abs(v.y - hit.height) < kFitWindow))
                continue;
            v.y = place(v.x, v.y, v.z, hit.height);
            if (!toLocal)
                toLocal = inverted(world);
            const Vector3 local = transformed(v, *toLocal);
            vertex.position = {writeStored(local.x, part), writeStored(local.y, part), writeStored(local.z, part)};
        }
    };

    // The asphalt first, on the ground; each move kept by where it was made (x, its height before, z, the move)
    Cells<double> moves;
    const bool anyPaint = std::ranges::any_of(layers, &Layer::paint);
    std::optional<SurfaceMoves> surface;
    if (anyPaint)
        surface.emplace();
    for (const Layer& layer : layers) {
        if (!layer.road)
            continue;
        const Matrix& world = tree.objects[layer.object].world;
        std::vector<float> before;
        if (surface)
            before = worldPositions(*layer.part, world);
        fit(layer, [&](double x, double y, double z, double groundY) {
            std::vector<double>& cell = moves[{std::floor(x / kCarryFade), std::floor(z / kCarryFade)}];
            cell.insert(cell.end(), {x, y, z, groundY - y});
            return groundY;
        });
        if (surface)
            surface->add(*layer.part, before, worldPositions(*layer.part, world));
    }

    /// The move of the asphalt around (x, y, z) on its level, weighted by distance, and how far its nearest fitted
    /// vertex is (infinity: none)
    struct Carried {
        double dy;
        double near;
    };
    const auto carry = [&](double x, double y, double z) {
        const double cx = std::floor(x / kCarryFade);
        const double cz = std::floor(z / kCarryFade);
        double sw = 0.0;
        double sdy = 0.0;
        double near = kInfinity;
        for (double dz = -1; dz <= 1; dz++) {
            for (double dx = -1; dx <= 1; dx++) {
                const auto found = moves.find({cx + dx, cz + dz});
                if (found == moves.end())
                    continue;
                const std::vector<double>& cell = found->second;
                for (std::size_t k = 0; k < cell.size(); k += 4) {
                    const double d2 = js::pow(cell[k] - x, 2.0) + js::pow(cell[k + 2] - z, 2.0);
                    if (d2 >= kCarryFade * kCarryFade)
                        continue;
                    if (std::abs(cell[k + 1] - y) > kFitWindow + kCarrySlope * std::sqrt(d2))
                        continue;
                    const double w = 1.0 / (d2 + 0.01);
                    sw += w;
                    sdy += w * cell[k + 3];
                    near = js::min(near, d2);
                }
            }
        }
        return Carried{sw != 0.0 ? sdy / sw : 0.0, std::sqrt(near)};
    };
    // Then every other layer: as the asphalt next to it moved, blending into the ground away from it
    for (const Layer& layer : layers) {
        if (layer.road)
            continue;
        const double lift = layer.overlay ? kOverlayLift : 0.0;
        fit(layer, [&](double x, double y, double z, double groundY) {
            if (layer.paint && surface)
                if (const std::optional<double> under = surface->moveAt(x, y, z))
                    return y + *under;
            const auto [dy, near] = carry(x, y, z);
            const double laid = groundY + lift;
            if (near >= kCarryFade)
                return laid;
            if (near <= kCarryRadius)
                return y + dy;
            const double t = (near - kCarryRadius) / (kCarryFade - kCarryRadius);
            const double w = t * t * (3.0 - 2.0 * t);
            return y + dy + (laid - (y + dy)) * w;
        });
    }

    // What Three.js shares, the other copies of a fitted geometry take
    std::unordered_map<std::string, const MeshPart*> fitted;
    for (const Layer& layer : layers)
        fitted.emplace(layer.part->geometry, layer.part);
    for (Mesh& mesh : model.meshes)
        for (MeshPart& part : mesh.parts)
            if (const auto found = fitted.find(part.geometry); found != fitted.end() && found->second != &part)
                for (std::size_t i = 0; i < part.vertices.size() && i < found->second->vertices.size(); i++)
                    part.vertices[i].position = found->second->vertices[i].position;
}

} // namespace lcd
