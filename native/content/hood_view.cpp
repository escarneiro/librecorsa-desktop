#include "content/hood_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <vector>

namespace lcd {

namespace {

/// Below the driver's eye, where a windscreen is still in front of it (m)
constexpr double kUnderEye = 0.05;
/// Between the glass and the camera, and between the hood and the camera (m)
constexpr double kAhead = 0.12;
constexpr double kOver = 0.12;
/// In an open car: where a windscreen would be, from the eye (m)
constexpr double kNoGlass = 0.9;
/// Across the middle of the car, where the hood and glass are felt for (m)
constexpr std::array kAcross{-0.24, -0.16, -0.08, 0.0, 0.08, 0.16, 0.24};
/// Along the hood (m)
constexpr double kAlong = 0.05;
/// More than any car, up and forwards (m)
constexpr double kFar = 100.0;

using Triangle = std::array<Vector3, 3>;

/// Every triangle of the body: its glass too, and not the driver
std::vector<Triangle> bodyOf(const Model& model) {
    const auto named = [&](std::size_t node, std::string_view name) { return model.nodes[node].name == name; };
    const std::vector<Matrix> world = model.worldMatrices();
    std::vector<Triangle> out;
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        if (!model.nodes[n].mesh)
            continue;
        bool body = false;
        bool drawn = true;
        for (std::optional<std::size_t> at = n; at; at = model.nodes[*at].parent) {
            body = body || named(*at, "BODY");
            drawn = drawn && !model.nodes[*at].hidden && !named(*at, "DRIVER");
        }
        if (!body || !drawn)
            continue;
        for (const MeshPart& part : model.meshes[*model.nodes[n].mesh].parts) {
            const auto corner = [&](std::size_t i) {
                const auto& p = part.vertices[part.indices[i]].position;
                return transformed({p[0], p[1], p[2]}, world[n]);
            };
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3)
                out.push_back({corner(i), corner(i + 1), corner(i + 2)});
        }
    }
    return out;
}

/// Where a line meets a triangle, as `along` at that point. The line runs along one axis: `u` and `v` are the other
/// two, at 0, 0 on it.
template <typename U, typename V, typename Along>
std::optional<double> meets(const Triangle& t, U u, V v, Along along) {
    const std::array<double, 3> us{u(t[0]), u(t[1]), u(t[2])};
    const std::array<double, 3> vs{v(t[0]), v(t[1]), v(t[2])};
    // Twice the areas of the parts opposite each corner
    const double a = us[1] * vs[2] - us[2] * vs[1];
    const double b = us[2] * vs[0] - us[0] * vs[2];
    const double c = us[0] * vs[1] - us[1] * vs[0];
    const bool inside = (a >= 0.0 && b >= 0.0 && c >= 0.0) || (a <= 0.0 && b <= 0.0 && c <= 0.0);
    const double whole = a + b + c;
    if (!inside || whole == 0.0)
        return std::nullopt;
    return (a * along(t[0]) + b * along(t[1]) + c * along(t[2])) / whole;
}

} // namespace

std::optional<Vector3> hoodPlace(const Model& model, const Vector3& eye) {
    const std::vector<Triangle> body = bodyOf(model);
    const double height = eye.y - kUnderEye;
    // The first of the car that a line from ahead meets
    double glass = -kFar;
    double nose = -kFar;
    for (const Triangle& t : body) {
        for (const Vector3& corner : t)
            nose = std::max(nose, corner.z);
        for (const double x : kAcross)
            if (const auto z = meets(
                    t, [x](const Vector3& p) { return p.x - x; }, [height](const Vector3& p) { return p.y - height; },
                    [](const Vector3& p) { return p.z; }))
                glass = std::max(glass, *z);
    }
    if (nose <= eye.z)
        return std::nullopt;
    if (glass <= eye.z)
        glass = std::min(eye.z + kNoGlass, nose);
    const double z = glass + kAhead;
    // The top of all that is under the camera and ahead of it
    double top = -kFar;
    for (const Triangle& t : body) {
        const auto [low, high] = std::minmax({t[0].z, t[1].z, t[2].z});
        const double first = std::max(0.0, std::ceil((low - z) / kAlong));
        for (double i = first; z + i * kAlong <= high; i++)
            for (const double x : kAcross)
                if (const auto y = meets(
                        t, [x](const Vector3& p) { return p.x - x; },
                        [&](const Vector3& p) { return p.z - (z + i * kAlong); },
                        [](const Vector3& p) { return p.y; }))
                    top = std::max(top, *y);
    }
    return Vector3{0.0, std::max(height, top + kOver), z};
}

} // namespace lcd
