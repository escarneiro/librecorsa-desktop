#include "content/city_streets.hpp"

#include "core/matrix.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <set>
#include <string_view>

namespace lcd {

namespace {

/// A barrier's length, and from one to the next; half its depth at its foot, and how far a row runs on past each
/// kerb (m; LENGTH_M, PITCH_M, HALF_DEPTH_M, PAST_KERB_M)
constexpr double kLong = 2.0;
constexpr double kPitch = 2.06;
constexpr double kHalfDepth = 0.3;
constexpr double kPastKerb = 2.5;
/// What it stands in the ground, for a road that isn't quite level (m)
constexpr double kSunk = 0.04;

/// One side of a barrier's section, from its foot up: half its depth, and how high
constexpr std::array<std::array<double, 2>, 5> kSection{
    {{kHalfDepth, 0.0}, {kHalfDepth, 0.16}, {0.15, 0.36}, {0.1, 0.86}, {0.075, 0.9}}};

/// `/^(Asphalt|LaneMarking)\d+_/`: a kerb's or a pavement's picture runs round its edge
bool liesFlat(std::string_view name) {
    for (const std::string_view start : {"Asphalt", "LaneMarking"}) {
        if (!name.starts_with(start))
            continue;
        const std::string_view rest = name.substr(start.size());
        const std::size_t digits = std::min(rest.find_first_not_of("0123456789"), rest.size());
        if (digits > 0 && digits < rest.size() && rest[digits] == '_')
            return true;
    }
    return false;
}

/// sRGB, as THREE.Color reads 0xRRGGBB
std::array<double, 4> colour(std::uint32_t hex) {
    std::array<double, 4> out{0.0, 0.0, 0.0, 1.0};
    for (std::size_t i = 0; i < 3; i++) {
        const double c = ((hex >> (16 - 8 * i)) & 0xFFU) / 255.0;
        out[i] = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    }
    return out;
}

/// @param corners seen from outside, the other way round than the clock
void addFace(MeshPart& part, const Matrix& at, std::initializer_list<std::array<double, 3>> corners) {
    std::vector<Vector3> placed;
    for (const auto& c : corners)
        placed.push_back({at[0] * c[0] + at[4] * c[1] + at[8] * c[2] + at[12],
                          at[1] * c[0] + at[5] * c[1] + at[9] * c[2] + at[13],
                          at[2] * c[0] + at[6] * c[1] + at[10] * c[2] + at[14]});
    const Vector3 n = normalized(cross(placed[1] - placed[0], placed[2] - placed[0]));
    const auto first = static_cast<std::uint32_t>(part.vertices.size());
    for (const Vector3& p : placed)
        part.vertices.push_back({{static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)},
                                 {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)},
                                 {0.0F, 0.0F}});
    for (std::uint32_t i = 2; i < placed.size(); i++)
        part.indices.insert(part.indices.end(), {first, first + i - 1, first + i});
}

void addBarrier(MeshPart& part, const Matrix& at) {
    constexpr double end = kLong / 2.0;
    for (std::size_t i = 0; i + 1 < kSection.size(); i++) {
        const auto [x0, y0] = kSection[i];
        const auto [x1, y1] = kSection[i + 1];
        addFace(part, at, {{x0, y0, end}, {x0, y0, -end}, {x1, y1, -end}, {x1, y1, end}});
        addFace(part, at, {{-x0, y0, -end}, {-x0, y0, end}, {-x1, y1, end}, {-x1, y1, -end}});
        addFace(part, at, {{-x0, y0, end}, {x0, y0, end}, {x1, y1, end}, {-x1, y1, end}});
        addFace(part, at, {{x0, y0, -end}, {-x0, y0, -end}, {-x1, y1, -end}, {x1, y1, -end}});
    }
    const auto [x, y] = kSection.back();
    addFace(part, at, {{-x, y, end}, {x, y, end}, {x, y, -end}, {-x, y, -end}});
}

} // namespace

void layCityRoad(Model& model) {
    const std::vector<Matrix> world = model.worldMatrices();
    std::set<std::size_t> done;
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        const std::optional<std::size_t> mesh = model.nodes[n].mesh;
        if (!mesh || !done.insert(*mesh).second)
            continue;
        const Matrix& at = world[n];
        for (MeshPart& part : model.meshes[*mesh].parts) {
            if (!part.material || !liesFlat(model.materials[*part.material].name))
                continue;
            // Whole pictures off, near this piece of road: the numbers stay small, and it meets the next one unseen
            double fromU = 0.0;
            double fromV = 0.0;
            for (std::size_t i = 0; i < part.vertices.size(); i++) {
                Vertex& v = part.vertices[i];
                const auto [px, py, pz] = v.position;
                const double x = at[0] * px + at[4] * py + at[8] * pz + at[12];
                const double z = at[2] * px + at[6] * py + at[10] * pz + at[14];
                if (i == 0) {
                    fromU = std::floor(x);
                    fromV = std::floor(z);
                }
                v.uv = {static_cast<float>(x - fromU), static_cast<float>(z - fromV)};
            }
        }
    }
}

void closeStreets(Model& model, std::span<const ClosedStreet> streets) {
    if (streets.empty())
        return;
    Mesh mesh;
    mesh.name = "Road_Closures";
    for (const std::uint32_t hex : {0xA81F16U, 0xD9D9D4U}) {
        Material m;
        m.name = "Road_Closures";
        m.baseColor = colour(hex);
        m.metallic = 0.0;
        m.roughness = 0.55;
        MeshPart& part = mesh.parts.emplace_back();
        part.material = model.materials.size();
        model.materials.push_back(std::move(m));
    }
    for (const ClosedStreet& street : streets) {
        const auto count = std::max(1L, std::lround((street.width + kPastKerb * 2.0) / kPitch));
        for (long i = 0; i < count; i++) {
            const double along = (static_cast<double>(i) - static_cast<double>(count - 1) / 2.0) * kPitch;
            // Its x outwards, its length across the street
            const Matrix at{street.outX,
                            0.0,
                            street.outZ,
                            0.0,
                            0.0,
                            1.0,
                            0.0,
                            0.0,
                            -street.outZ,
                            0.0,
                            street.outX,
                            0.0,
                            street.middle.x + street.outX * kHalfDepth - street.outZ * along,
                            street.middle.y - kSunk,
                            street.middle.z + street.outZ * kHalfDepth + street.outX * along,
                            1.0};
            addBarrier(mesh.parts[static_cast<std::size_t>(i % 2)], at);
        }
    }
    Node node;
    node.name = "Road_Closures";
    node.local = placement({}, {});
    node.mesh = model.meshes.size();
    node.casts.assign(mesh.parts.size(), true);
    // A street narrower than one barrier has no white one
    std::erase_if(mesh.parts, [](const MeshPart& part) { return part.vertices.empty(); });
    model.meshes.push_back(std::move(mesh));
    model.roots.push_back(model.nodes.size());
    // Three.js's names are made scene by scene
    if (model.shownScene)
        model.scenes[*model.shownScene].nodes.push_back(model.nodes.size());
    model.nodes.push_back(std::move(node));
}

} // namespace lcd
