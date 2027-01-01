#include "content/car_mirrors.hpp"

#include "content/three_tree.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>

namespace lcd {

namespace {

constexpr double kPerDegree = std::numbers::pi / 180.0;
/// Glass closer than this to edge-on (cosine of the angle to the eye's ray) reflects nothing
constexpr double kLeastFacing = 0.1;
/// Below level, where the ray through the middle of an upright glass goes: the road in the lower part
constexpr double kAim = -1.0 * kPerDegree;
/// Glass whose normal is within this (sine) of level is taken as modelled upright, not aimed
constexpr double kUpright = 0.02;
/// Where else the ray through the middle may go (rad up from level) before the glass is aimed all the same
constexpr double kLowestAim = -4.0 * kPerDegree;
constexpr double kHighestAim = 2.0 * kPerDegree;
/// How far away from the car a side mirror's inner edge may look, or across it, before it is turned (rad)
constexpr double kMostAcross = -3.0 * kPerDegree;
constexpr double kMostOut = 10.0 * kPerDegree;
constexpr double kSettled = 0.01 * kPerDegree;
constexpr int kAimRounds = 4;
/// Nearer to the middle of the car than this is an interior mirror (m)
constexpr double kInterior = 0.15;
/// Farther out is a mirror for the car's side (m)
constexpr double kSide = 0.25;
/// Round what the mirrors reflect, as a share of its size
constexpr double kMargin = 0.03;
constexpr double kPixels = 256.0 * 128.0;
/// Glass smaller than this isn't worth a picture (pixels across)
constexpr double kLeastPixels = 8.0;

/// What is seen in a mirror along `ray`
Vector3 reflected(const Vector3& ray, const Vector3& normal) {
    return ray + normal * (-2.0 * dot(ray, normal));
}

/// Turns the glass so that the ray from the eye through its middle leaves it this far up from level and out
/// from straight back; as it does now where none is asked for
void aimRay(Vector3& normal, const Vector3& centre, const Vector3& eye, std::optional<double> up,
            std::optional<double> out) {
    const Vector3 ray = normalized(centre - eye);
    const Vector3 now = reflected(ray, normal);
    const double level = std::hypot(now.x, now.z);
    if (!(level > 1e-6))
        return;
    const double pitch = up.value_or(std::atan2(now.y, level));
    const double yaw = out.value_or(std::atan2(now.x, -now.z));
    const Vector3 wanted{std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
    normal = normalized(wanted - ray);
}

/// How far out from straight back the glass's innermost ray goes
/// @param side 1 for the car's left, -1 for its right
double innerEdge(const Vector3& normal, const Vector3& eye, std::span<const Vector3> corners,
                 const std::vector<std::size_t>& triangles, double side) {
    double inner = std::numeric_limits<double>::infinity();
    for (const std::size_t t : triangles)
        for (std::size_t k = 0; k < 3; k++) {
            const Vector3 ray = reflected(normalized(corners[3 * t + k] - eye), normal);
            inner = std::min(inner, std::atan2(ray.x * side, -ray.z));
        }
    return inner;
}

/// Sets the glass as a driver would
void aim(Vector3& normal, const Vector3& centre, const Vector3& eye, std::span<const Vector3> corners,
         const std::vector<std::size_t>& triangles) {
    const double pitch = std::asin(std::clamp(reflected(normalized(centre - eye), normal).y, -1.0, 1.0));
    const bool tilts = std::abs(normal.y) < kUpright || pitch < kLowestAim || pitch > kHighestAim;
    const double side = std::abs(centre.x) > kInterior ? js::sign(centre.x) : 0.0;
    // Turning it about the vertical turns what it shows by about twice as much, so a few rounds settle both
    for (int round = 0; round < kAimRounds; round++) {
        if (tilts || side == 0.0)
            aimRay(normal, centre, eye, tilts ? std::optional(kAim) : std::nullopt,
                   side == 0.0 ? std::optional(0.0) : std::nullopt);
        if (side == 0.0)
            return;
        const double inner = innerEdge(normal, eye, corners, triangles, side);
        const double wanted = std::clamp(inner, kMostAcross, kMostOut);
        if (std::abs(wanted - inner) < kSettled)
            return;
        normal = normalized(rotated(normal, aroundAxis({0.0, 1.0, 0.0}, -(wanted - inner) * side / 2.0)));
    }
}

/// Triangles that share a corner, to a tenth of a millimetre, each lot in the order of its first
std::vector<std::vector<std::size_t>> joined(std::span<const Vector3> corners) {
    std::vector<std::size_t> parent(corners.size() / 3);
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto find = [&](std::size_t i) {
        while (parent[i] != i)
            i = parent[i] = parent[parent[i]];
        return i;
    };
    std::map<std::array<double, 3>, std::size_t> owners;
    for (std::size_t i = 0; i < 3 * parent.size(); i++) {
        const Vector3& p = corners[i];
        const auto [owner, isNew] = owners.try_emplace(
            {js::round(p.x * 1e4) + 0.0, js::round(p.y * 1e4) + 0.0, js::round(p.z * 1e4) + 0.0}, i / 3);
        if (!isNew)
            parent[find(i / 3)] = find(owner->second);
    }
    std::vector<std::vector<std::size_t>> out;
    std::map<std::size_t, std::size_t> places;
    for (std::size_t t = 0; t < parent.size(); t++) {
        const auto [place, isNew] = places.try_emplace(find(t), out.size());
        if (isNew)
            out.emplace_back();
        out[place->second].push_back(t);
    }
    return out;
}

Vector3 wide(const std::array<float, 3>& v) {
    return {v[0], v[1], v[2]};
}

std::array<float, 3> single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// As the web's `createMirrorOffMaterial`: dark and a little glossy, like a screen that is off
Material offGlass() {
    Material out;
    out.name = "mirror_off";
    out.baseColor = {5.0 / 255.0 / 12.92, 7.0 / 255.0 / 12.92, 10.0 / 255.0 / 12.92, 1.0};
    out.metallic = 0.0;
    out.roughness = 0.3;
    out.finish.reflection = 0.6;
    out.doubleSided = true;
    return out;
}

/// A mirror as a model has it: polished metal, and no picture of its own
bool isPolished(const Material& m) {
    std::string name = m.name;
    std::ranges::transform(name, name.begin(),
                           [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return !m.unlit && name.find("mirror") != std::string::npos && m.metallic >= 0.8 && m.roughness <= 0.2 &&
           !m.baseColorTexture;
}

/// The glass of the AMG GT3 that comes with the game, for its wing mirrors, its interior mirror and the
/// screen of its rear camera: one mesh, with its maker's placeholder material (the web's `gt3MirrorPatches`,
/// which shows a flat picture on each)
std::vector<std::size_t> unmarkedGlass(const Model& model, const ThreeTree& tree) {
    std::vector<std::size_t> out;
    bool amg = false;
    for (std::size_t i = 0; i < tree.objects.size(); i++) {
        const ThreeObject& object = tree.objects[i];
        if (!object.mesh || !object.node)
            continue;
        const auto material = model.meshes[*object.mesh].parts[object.part].material;
        if (!material)
            continue;
        // The lights over its dash, which only it has: the dash itself has another material by now
        amg = amg || model.materials[*material].name == "MI_Mercedes_AMG_GT3_Evo_Interactive_Lights";
        if (model.materials[*material].name == "WorldGridMaterial")
            out.push_back(i);
    }
    return amg ? out : std::vector<std::size_t>{};
}

} // namespace

std::vector<GlassIsland> glassIslands(std::span<const Vector3> corners, const Vector3& eye) {
    std::vector<GlassIsland> out;
    for (std::vector<std::size_t>& triangles : joined(corners)) {
        GlassIsland island;
        Vector3 facing;
        for (const std::size_t t : triangles) {
            const Vector3 &a = corners[3 * t], &b = corners[3 * t + 1], &c = corners[3 * t + 2];
            Vector3 normal = cross(b - a, c - a);
            const double twice = length(normal);
            if (!(twice > 0.0))
                continue;
            const Vector3 middle = (a + b + c) * (1.0 / 3.0);
            // Each on its own, or glass with two sides would cancel itself out
            if (dot(normal, eye - middle) < 0.0)
                normal = normal * -1.0;
            facing += normal;
            island.centre += middle * twice;
            island.area += twice / 2.0;
        }
        if (!(island.area > 0.0))
            continue;
        island.centre = island.centre * (1.0 / (2.0 * island.area));
        for (const std::size_t t : triangles)
            for (std::size_t k = 0; k < 3; k++)
                island.radius = std::max(island.radius, distance(corners[3 * t + k], island.centre));
        Vector3 normal = normalized(facing);
        if (dot(normal, normalized(eye - island.centre)) >= kLeastFacing) {
            aim(normal, island.centre, eye, corners, triangles);
            island.normal = normal;
        }
        island.triangles = std::move(triangles);
        out.push_back(std::move(island));
    }
    return out;
}

std::optional<std::array<double, 2>> mirrorLookup(const Vector3& place, const Vector3& normal,
                                                  const Vector3& eye, const Vector3& camera) {
    const Vector3 at = reflected(normalized(place - eye), normal) * kMirrorFocus + place - camera;
    if (!(at.z < -1e-3))
        return std::nullopt;
    return std::array{at.x / -at.z, at.y / -at.z};
}

std::optional<RearWindow> fitRearWindow(std::span<const MirrorPane> panes, const Vector3& eye) {
    RearWindow out;
    double area = 0.0;
    for (const MirrorPane& pane : panes)
        for (const GlassIsland& island : pane.islands)
            if (island.normal) {
                out.camera += island.centre * island.area;
                area += island.area;
            }
    if (!(area > 0.0))
        return std::nullopt;
    out.camera = out.camera * (1.0 / area);
    constexpr double kNone = std::numeric_limits<double>::infinity();
    out.left = out.bottom = kNone;
    out.right = out.top = -kNone;
    for (const MirrorPane& pane : panes)
        for (const GlassIsland& island : pane.islands)
            for (const std::size_t t : island.triangles)
                for (std::size_t k = 0; k < 3 && island.normal; k++)
                    if (const auto at =
                            mirrorLookup(pane.corners[3 * t + k], *island.normal, eye, out.camera)) {
                        out.left = std::min(out.left, (*at)[0]);
                        out.right = std::max(out.right, (*at)[0]);
                        out.bottom = std::min(out.bottom, (*at)[1]);
                        out.top = std::max(out.top, (*at)[1]);
                    }
    if (!(out.right > out.left) || !(out.top > out.bottom))
        return std::nullopt;
    const double across = (out.right - out.left) * kMargin;
    const double along = (out.top - out.bottom) * kMargin;
    out.left -= across;
    out.right += across;
    out.bottom -= along;
    out.top += along;
    const double aspect = (out.right - out.left) / (out.top - out.bottom);
    const auto fours = [](double pixels, double least, double most) {
        return std::clamp(js::round(pixels / 4.0) * 4.0, least, most);
    };
    const double width = fours(std::sqrt(kPixels * aspect), 32.0, 1024.0);
    out.width = static_cast<std::uint32_t>(width);
    out.height = static_cast<std::uint32_t>(fours(kPixels / width, 16.0, 512.0));
    return out;
}

CarMirrors::CarMirrors(Model& model, const Vector3& eye) : eye_(eye) {
    const ThreeTree tree = threeTree(model, "");
    // Every mesh at or under a node that the converter marked, once
    std::vector<std::size_t> marked;
    tree.traverse([&](std::size_t i) {
        if (jsTruthy(tree.objects[i].userData, "mirror"))
            tree.traverse(i, [&](std::size_t under) {
                if (tree.objects[under].mesh && std::ranges::find(marked, under) == marked.end())
                    marked.push_back(under);
            });
    });
    if (marked.empty())
        marked = unmarkedGlass(model, tree);
    const std::size_t off = model.materials.size();
    if (marked.empty()) {
        for (const ThreeObject& object : tree.objects) {
            if (!object.mesh || !object.node)
                continue;
            const auto material = model.meshes[*object.mesh].parts[object.part].material;
            if (material && isPolished(model.materials[*material]))
                dark_.push_back({{*object.node, object.part}, off});
        }
    }
    std::vector<MirrorPane> panes;
    for (const std::size_t i : marked) {
        const ThreeObject& object = tree.objects[i];
        const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
        MirrorPane pane;
        for (const std::uint32_t v : part.indices)
            pane.corners.push_back(wide(single(transformed(wide(part.vertices[v].position), object.world))));
        pane.islands = glassIslands(pane.corners, eye);
        if (std::ranges::none_of(pane.islands, [](const GlassIsland& g) { return g.normal.has_value(); }))
            continue;
        parts_.push_back({*object.node, object.part});
        dark_.push_back({parts_.back(), off});
        const Sheet sheet{static_cast<std::uint32_t>(corners_.size()),
                          static_cast<std::uint32_t>(pane.corners.size()),
                          part.material && model.materials[*part.material].doubleSided};
        for (const Vector3& corner : pane.corners)
            corners_.push_back({single(corner), {}});
        for (const GlassIsland& island : pane.islands)
            for (const std::size_t t : island.triangles)
                for (std::size_t k = 0; k < 3; k++)
                    corners_[sheet.first + 3 * t + k].normal = single(island.normal.value_or(Vector3{}));
        // A node that turns things inside out turns their faces round as well
        const Matrix& w = object.world;
        if (dot(cross(column(w, 0), column(w, 1)), column(w, 2)) < 0.0)
            for (std::size_t t = sheet.first; t + 2 < corners_.size(); t += 3)
                std::swap(corners_[t + 1], corners_[t + 2]);
        sheets_.push_back(sheet);
        panes.push_back(std::move(pane));
    }
    window_ = fitRearWindow(panes, eye);
    if (window_) {
        for (MirrorPane& pane : panes)
            for (GlassIsland& island : pane.islands)
                if (island.normal)
                    islands_.push_back(std::move(island));
    } else if (!marked.empty()) {
        dark_.clear();
        parts_.clear();
        corners_.clear();
        sheets_.clear();
    }
    if (!dark_.empty())
        model.materials.push_back(offGlass());
}

bool CarMirrors::coverSides() const {
    return std::ranges::any_of(islands_, [](const GlassIsland& g) { return std::abs(g.centre.x) > kSide; });
}

bool CarMirrors::inView(const Matrix& body, const Onlooker& from, bool framed) const {
    const double halfTall = std::tan(from.fieldOfView / 2.0);
    const double halfWide = halfTall * from.aspect;
    return std::ranges::any_of(islands_, [&](const GlassIsland& island) {
        const Vector3 centre = transformed(island.centre, body);
        const Vector3 facing = column(body, 0) * island.normal->x + column(body, 1) * island.normal->y +
                               column(body, 2) * island.normal->z;
        const Vector3 toEye = from.place - centre;
        const double away = length(toEye);
        if (!(dot(facing, toEye) > 0.0) || !(away > 0.0))
            return false;
        const double x = -dot(toEye, from.right);
        const double y = -dot(toEye, from.up);
        const double ahead = dot(toEye, from.back);
        // How far it is outside each side of what the picture shows
        const auto outside = [&](double at, double half) {
            return (std::abs(at) - ahead * half) / std::hypot(1.0, half);
        };
        if (outside(x, halfWide) > island.radius || outside(y, halfTall) > island.radius ||
            from.nearest - ahead > island.radius)
            return false;
        if (framed && (std::abs(x) > ahead * halfWide || std::abs(y) > ahead * halfTall))
            return false;
        return island.radius / away * from.pixelsTall / halfTall >= kLeastPixels;
    });
}

} // namespace lcd
