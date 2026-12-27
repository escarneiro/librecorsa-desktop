#include "content/windscreen.hpp"

#include "content/extfx_values.hpp"
#include "content/three_tree.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace lcd {

namespace {

constexpr std::array<std::string_view, 6> kGlass{"glass",      "window",  "windscreen",
                                                 "windshield", "glaaass", "glss"};
constexpr std::array<std::string_view, 14> kOther{"light",   "lamp",   "lens",    "led",         "screen",
                                                  "display", "mirror", "sticker", "black_glass", "indicator",
                                                  "steer",   "wheel",  "dash",    "gauge"};

/// How a windscreen usually faces: forwards and up
const Vector3 kLeans = normalized(Vector3{0.0, 0.7, 0.714});
/// A windscreen's face is at least this much that way (cosine)
constexpr double kFaces = 0.55;
/// And a side window's at least this much sideways
constexpr double kFacesAside = 0.7;
/// Less glass than this is a lamp or a mirror's rim (m²)
constexpr double kLeastScreen = 0.15;
constexpr double kLeastWindow = 0.04;
/// Glass farther off the plane than this doesn't stretch the windscreen (m)
constexpr double kOffPlane = 0.15;
/// Of its glass, seen by the front, for a pane to be drawn on its fronts
constexpr double kFronts = 0.3;

bool hasAny(const std::string& name, std::span<const std::string_view> words) {
    return std::ranges::any_of(words, [&](std::string_view word) { return name.find(word) != name.npos; });
}

/// Not the word in "windscreen", which the web takes for a screen in the dash: it knows most parts by their
/// material alone
std::string withoutWindscreen(std::string name) {
    constexpr std::string_view kWord = "windscreen";
    for (std::size_t at = 0; (at = name.find(kWord)) != name.npos;)
        name.replace(at, kWord.size(), "wind");
    return name;
}

bool isWindow(const Model& model, const ThreeTree& tree, const ThreeObject& object) {
    const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
    if (!part.material || (object.node && model.nodes[*object.node].hidden))
        return false;
    const Material& material = model.materials[*part.material];
    if (material.alphaMode != AlphaMode::Blend)
        return false;
    const std::string named = lowerCase(material.name);
    if (!hasAny(named, kGlass) || hasAny(withoutWindscreen(named), kOther))
        return false;
    for (const ThreeObject* at = &object;; at = &tree.objects[*at->parent]) {
        if (hasAny(withoutWindscreen(lowerCase(at->name)), kOther))
            return false;
        if (!at->parent)
            return true;
    }
}

struct Triangle {
    Vector3 a, b, c;
    /// Its winding's side
    Vector3 normal;
    /// Twice its area (m²)
    double size = 0.0;
};

/// Of all windows, those whose middle is where `near` says
void eachPane(const Model& model, const ThreeTree& tree, const std::function<bool(const Vector3&)>& near,
              const std::function<void(PartPlace, bool mirrored, const Triangle&)>& take) {
    tree.traverse([&](std::size_t i) {
        const ThreeObject& object = tree.objects[i];
        if (!object.mesh || !isWindow(model, tree, object))
            return;
        const Matrix& m = object.world;
        const bool mirrored = dot(cross(column(m, 0), column(m, 1)), column(m, 2)) < 0.0;
        const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
        const auto corner = [&](std::size_t k) {
            const auto& p = part.vertices[part.indices[k]].position;
            return transformed({p[0], p[1], p[2]}, m);
        };
        for (std::size_t k = 0; k + 2 < part.indices.size(); k += 3) {
            Triangle t{corner(k), corner(k + 1), corner(k + 2), {}, 0.0};
            if (!near((t.a + t.b + t.c) * (1.0 / 3.0)))
                continue;
            const Vector3 n = cross(t.b - t.a, t.c - t.a);
            t.size = length(n);
            if (t.size < 1e-10)
                continue;
            t.normal = n / t.size;
            take({*object.node, object.part}, mirrored, t);
        }
    });
}

bool seenByFront(const Triangle& t, bool mirrored, const Vector3& eye) {
    const Vector3 middle = (t.a + t.b + t.c) * (1.0 / 3.0);
    return (dot(t.normal, eye - middle) > 0.0) != mirrored;
}

} // namespace

Vector3 Windscreen::onGlass(const Vector3& place) const {
    const Vector3 from = place - origin;
    return {dot(from, across) - left, dot(from, up) - bottom, dot(from, out)};
}

std::optional<Windscreen> findWindscreen(const Model& model, const Vector3& eye) {
    const ThreeTree tree = threeTree(model, "");
    Windscreen out;
    Vector3 normals;
    Vector3 middles;
    double area = 0.0;
    double fronts = 0.0;
    std::vector<Vector3> corners;
    eachPane(
        model, tree,
        [&](const Vector3& at) {
            const double ahead = at.z - eye.z;
            const double above = at.y - eye.y;
            return ahead >= 0.2 && ahead <= 1.6 && above >= -0.45 && above <= 0.6 && std::abs(at.x) <= 1.0;
        },
        [&](PartPlace part, bool mirrored, const Triangle& t) {
            const double facing = dot(t.normal, kLeans);
            if (std::abs(facing) < kFaces)
                return;
            const double size = t.size * 0.5;
            if (seenByFront(t, mirrored, eye))
                fronts += size;
            // Outwards, whichever way its corners go round
            normals += t.normal * ((facing >= 0.0 ? 1.0 : -1.0) * size);
            middles += (t.a + t.b + t.c) * (1.0 / 3.0) * size;
            area += size;
            corners.insert(corners.end(), {t.a, t.b, t.c});
            if (out.parts.empty() || !(out.parts.back() == part))
                out.parts.push_back(part);
        });
    if (area < kLeastScreen)
        return std::nullopt;
    out.fronts = fronts > kFronts * area;
    out.out = normalized(normals);
    out.origin = middles / area;
    out.across = normalized(Vector3{1.0, 0.0, 0.0} + out.out * -out.out.x);
    out.up = normalized(cross(out.out, out.across));
    if (out.up.y < 0.0)
        out.up = out.up * -1.0;
    constexpr double kFar = std::numeric_limits<double>::infinity();
    out.left = out.bottom = kFar;
    out.right = out.top = -kFar;
    for (const Vector3& corner : corners) {
        const Vector3 from = corner - out.origin;
        if (std::abs(dot(from, out.out)) > kOffPlane)
            continue;
        const double u = dot(from, out.across);
        const double v = dot(from, out.up);
        out.left = std::min(out.left, u);
        out.right = std::max(out.right, u);
        out.bottom = std::min(out.bottom, v);
        out.top = std::max(out.top, v);
    }
    return out;
}

std::vector<SideWindow> findSideWindows(const Model& model, const Vector3& eye) {
    struct Pane {
        PartPlace part;
        double area = 0.0;
        double fronts = 0.0;
    };
    std::vector<Pane> panes;
    eachPane(
        model, threeTree(model, ""),
        [&](const Vector3& at) {
            const double ahead = at.z - eye.z;
            const double above = at.y - eye.y;
            return ahead >= -1.3 && ahead <= 0.9 && above >= -0.5 && above <= 0.6 && std::abs(at.x) <= 1.3;
        },
        [&](PartPlace part, bool mirrored, const Triangle& t) {
            if (std::abs(t.normal.x) < kFacesAside)
                return;
            if (panes.empty() || !(panes.back().part == part))
                panes.push_back({part});
            panes.back().area += t.size * 0.5;
            if (seenByFront(t, mirrored, eye))
                panes.back().fronts += t.size * 0.5;
        });
    std::vector<SideWindow> out;
    for (const Pane& pane : panes)
        if (pane.area > kLeastWindow)
            out.push_back({pane.part, pane.fronts > kFronts * pane.area});
    return out;
}

CarGlass carGlass(const Model& model, const Vector3& eye) {
    CarGlass out;
    out.windscreen = findWindscreen(model, eye);
    if (!out.windscreen)
        return out;
    std::vector<std::pair<PartPlace, CarGlass::Sheet>> parts;
    for (const PartPlace& part : out.windscreen->parts)
        parts.push_back({part, {0, 0, out.windscreen->fronts, false}});
    for (const SideWindow& window : findSideWindows(model, eye))
        parts.push_back({window.part, {0, 0, window.fronts, true}});
    const ThreeTree tree = threeTree(model, "");
    tree.traverse([&](std::size_t i) {
        const ThreeObject& object = tree.objects[i];
        for (const auto& [place, kind] : parts) {
            if (!object.mesh || !object.node || !(PartPlace{*object.node, object.part} == place))
                continue;
            const Matrix& m = object.world;
            const Vector3 x = column(m, 0);
            const Vector3 y = column(m, 1);
            const Vector3 z = column(m, 2);
            const bool mirrored = dot(cross(x, y), z) < 0.0;
            const double side = mirrored ? -1.0 : 1.0;
            const MeshPart& part = model.meshes[*object.mesh].parts[object.part];
            CarGlass::Sheet sheet = kind;
            sheet.first = out.corners.size();
            for (std::size_t k = 0; k + 2 < part.indices.size(); k += 3)
                for (const std::size_t corner : {k, mirrored ? k + 2 : k + 1, mirrored ? k + 1 : k + 2}) {
                    const Vertex& v = part.vertices[part.indices[corner]];
                    const Vector3 at = transformed({v.position[0], v.position[1], v.position[2]}, m);
                    // By the matrix's cofactors, as stretched surfaces need
                    const Vector3 n = normalized(
                        (cross(y, z) * v.normal[0] + cross(z, x) * v.normal[1] + cross(x, y) * v.normal[2]) *
                        side);
                    const auto single = [](const Vector3& p) {
                        return std::array{static_cast<float>(p.x), static_cast<float>(p.y),
                                          static_cast<float>(p.z)};
                    };
                    out.corners.push_back({single(at), single(n)});
                }
            sheet.count = out.corners.size() - sheet.first;
            out.sheets.push_back(sheet);
        }
    });
    return out;
}

} // namespace lcd
