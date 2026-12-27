#include "content/track_scenery.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

// Ported from buildCircuitScene in the web's src/lib/scene-builder.ts, with the sums in its order
namespace lcd {

namespace {

constexpr double kRunoffWidth = 12.5;
constexpr double kKerbWidth = 1.45;
/// How much of the lap one turn of the boards' picture covers
constexpr double kBoardMetres = 28.0;

struct Uv {
    double u, v;
};

std::array<float, 3> toFloat(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// Triangles of one material
class Shape {
public:
    void corner(const Vector3& at, const Vector3& normal, Uv uv) {
        part_.vertices.push_back(
            {toFloat(at), toFloat(normal), {static_cast<float>(uv.u), static_cast<float>(uv.v)}});
    }
    /// Between the last four corners a, b, c and d: the triangles abc and bdc, or facing the other way
    void quad(bool otherWay = false) {
        const auto a = static_cast<std::uint32_t>(part_.vertices.size() - 4);
        if (otherWay)
            part_.indices.insert(part_.indices.end(), {a, a + 2, a + 1, a + 1, a + 2, a + 3});
        else
            part_.indices.insert(part_.indices.end(), {a, a + 1, a + 2, a + 1, a + 3, a + 2});
    }
    MeshPart take() { return std::move(part_); }

private:
    MeshPart part_;
};

/// Puts the pieces together in a Model
class Builder {
public:
    std::size_t texture(Image image, Wrap wrapU, Wrap wrapV) {
        model.images.push_back(std::move(image));
        Texture texture;
        texture.image = model.images.size() - 1;
        texture.wrapU = wrapU;
        texture.wrapV = wrapV;
        model.textures.push_back(texture);
        return model.textures.size() - 1;
    }
    void add(Shape shape, Material material) {
        MeshPart part = shape.take();
        if (part.indices.empty())
            return;
        part.material = model.materials.size();
        Node node{};
        node.name = material.name;
        node.local = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        node.mesh = model.meshes.size();
        model.meshes.push_back({material.name, {}, {}});
        model.meshes.back().parts.push_back(std::move(part));
        model.materials.push_back(std::move(material));
        model.nodes.push_back(std::move(node));
    }
    Model model;
};

Material painted(const char* name, double roughness, double metallic, std::size_t texture) {
    Material out;
    out.name = name;
    out.roughness = roughness;
    out.metallic = metallic;
    out.baseColorTexture = texture;
    return out;
}

Material plain(const char* name, double roughness, const std::array<double, 4>& colour) {
    Material out;
    out.name = name;
    out.roughness = roughness;
    out.metallic = 0.0;
    out.baseColor = colour;
    return out;
}

/// A place beside the road: `across` metres to its right and `up` from its surface
Vector3 beside(const TrackSample& at, double across, double up) {
    return at.position + at.binormal * across + at.normal * up;
}

/// Metres from the centreline to the barrier. `side` is -1 on the left and 1 on the right.
double wallAt(const TrackSample& at, int side) {
    const double edge = at.width * 0.5;
    const double wall = side < 0 ? at.wall.left : at.wall.right;
    return wall > edge + 1.0 ? wall : edge + kRunoffWidth;
}

Shape road(const Track& track) {
    const auto& samples = track.samples();
    const double turns = js::max(30.0, js::round(track.length() / 30.0));
    const auto edge = [&](Shape& shape, std::size_t i) {
        const TrackSample& at = samples[i % samples.size()];
        const double v = static_cast<double>(i) / static_cast<double>(samples.size()) * turns;
        shape.corner(beside(at, -at.width * 0.5, 0.0), at.normal, {0.0, -v});
        shape.corner(beside(at, at.width * 0.5, 0.0), at.normal, {1.0, -v});
    };
    Shape out;
    for (std::size_t i = 0; i < samples.size(); i++) {
        edge(out, i);
        edge(out, i + 1);
        out.quad();
    }
    return out;
}

/// The chequered line: its light and its dark squares
std::array<Shape, 2> startLine(const TrackSample& at) {
    constexpr int columns = 14;
    constexpr int rows = 2;
    constexpr double length = 2.4;
    const double width = at.width - 0.5;
    const auto along = [&](int r) { return -length * 0.5 + (static_cast<double>(r) / rows) * length; };
    const auto across = [&](int c) { return -width * 0.5 + (static_cast<double>(c) / columns) * width; };
    std::array<Shape, 2> out;
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < columns; c++) {
            Shape& shape = out[static_cast<std::size_t>((r + c) % 2)];
            for (int corner = 0; corner < 4; corner++)
                shape.corner(at.position + at.tangent * along(r + corner / 2) +
                                 at.binormal * across(c + corner % 2) + at.normal * 0.016,
                             at.normal, {0.0, 0.0});
            shape.quad();
        }
    return out;
}

Shape runoff(const Track& track) {
    const auto& samples = track.samples();
    const std::size_t n = samples.size();
    const double turns = js::max(20.0, js::round(track.length() / 36.0));
    Shape out;
    for (std::size_t i = 0; i < n; i++) {
        const TrackSample& a = samples[i];
        const TrackSample& b = samples[(i + 1) % n];
        const double va = static_cast<double>(i) / static_cast<double>(n) * turns;
        const double vb = static_cast<double>(i + 1) / static_cast<double>(n) * turns;
        for (const int side : {-1, 1}) {
            // Each side has its half of the picture
            const double inner = side < 0 ? 0.496 : 0.504;
            const double outer = side < 0 ? 0.004 : 0.996;
            out.corner(beside(a, side * (a.width * 0.5), -0.01), a.normal, {inner, -va});
            out.corner(beside(a, side * wallAt(a, side), -0.04), a.normal, {outer, -va});
            out.corner(beside(b, side * (b.width * 0.5), -0.01), a.normal, {inner, -vb});
            out.corner(beside(b, side * wallAt(b, side), -0.04), a.normal, {outer, -vb});
            out.quad(side < 0);
        }
    }
    return out;
}

/// Red and white ones
std::array<Shape, 2> kerbs(const Track& track) {
    const auto& samples = track.samples();
    std::array<Shape, 2> out;
    for (std::size_t i = 0; i < samples.size(); i++) {
        const TrackSample& a = samples[i];
        const TrackSample& b = samples[(i + 1) % samples.size()];
        Shape& shape = out[i / 2 % 2];
        for (const int side : {-1, 1}) {
            if (!(side < 0 ? a.kerb.left : a.kerb.right))
                continue;
            for (const TrackSample* at : {&a, &b}) {
                const double edge = at->width * 0.5;
                shape.corner(beside(*at, side * (edge - 0.15), 0.03), a.normal, {0.0, 0.0});
                shape.corner(beside(*at, side * (edge + kKerbWidth), 0.05), a.normal, {0.0, 0.0});
            }
            shape.quad(side < 0);
        }
    }
    return out;
}

/// A flat field, a little under the lowest of the road
Shape grass(const Track& track) {
    constexpr double infinity = std::numeric_limits<double>::infinity();
    Vector3 low{infinity, infinity, infinity};
    Vector3 high{-infinity, -infinity, -infinity};
    for (const TrackSample& at : track.samples()) {
        low = {std::min(low.x, at.position.x), std::min(low.y, at.position.y),
               std::min(low.z, at.position.z)};
        high = {std::max(high.x, at.position.x), 0.0, std::max(high.z, at.position.z)};
    }
    const double half = (std::max(high.x - low.x, high.z - low.z) + 1600.0) / 2.0;
    const Vector3 centre{(low.x + high.x) * 0.5, low.y - 0.14, (low.z + high.z) * 0.5};
    constexpr double turns = 14.0;
    Shape out;
    for (int corner = 0; corner < 4; corner++) {
        const int right = corner % 2;
        const int near = corner / 2;
        out.corner({centre.x + (2 * right - 1) * half, centre.y, centre.z + (2 * near - 1) * half},
                   {0.0, 1.0, 0.0}, {right * turns, near * turns});
    }
    out.quad(true);
    return out;
}

/// A board that reads from a to b, with c over a and d over b
void board(Shape& shape, const std::array<Vector3, 4>& corners, const Vector3& normal, double from,
           double to) {
    shape.corner(corners[0], normal, {from, 1.0});
    shape.corner(corners[1], normal, {to, 1.0});
    shape.corner(corners[2], normal, {from, 0.0});
    shape.corner(corners[3], normal, {to, 0.0});
    shape.quad();
}

/// All around both sides; higher outside of bends and along some of the straights
void barriers(Shape& shape, const Track& track) {
    const auto& samples = track.samples();
    for (std::size_t i = 0; i < samples.size(); i++) {
        const bool last = i + 1 == samples.size();
        const TrackSample& a = samples[i];
        const TrackSample& b = samples[last ? 0 : i + 1];
        const double endS = last ? track.length() : b.s;
        for (const int side : {-1, 1}) {
            const bool outside = (side < 0 && a.curvature > 0.004) || (side > 0 && a.curvature < -0.004);
            const bool straight =
                std::abs(a.curvature) < 0.002 && std::fmod(std::floor(a.s / 35.0), 2.0) == 0.0;
            const double height = outside || straight ? 2.1 : 1.35;
            const Vector3 footA = beside(a, side * wallAt(a, side), -0.05);
            const Vector3 footB = beside(b, side * wallAt(b, side), -0.05);
            const Vector3 topA = footA + a.normal * height;
            const Vector3 topB = footB + b.normal * height;
            const Vector3 inward = a.binormal * -side;
            // Along the lap, the left one reads forwards and the right one backwards
            if (side < 0)
                board(shape, {footA, footB, topA, topB}, inward, a.s / kBoardMetres, endS / kBoardMetres);
            else
                board(shape, {footB, footA, topB, topA}, inward, -endS / kBoardMetres, -a.s / kBoardMetres);
        }
    }
}

/// Over the road
void bridge(Shape& shape, const TrackSample& at) {
    constexpr double bottom = 5.4;
    constexpr double top = 7.2;
    constexpr double depth = 1.2;
    constexpr double pillar = 0.7;
    const double half = at.width * 0.5 + 4.2;
    const Vector3 forward = normalized(at.tangent);
    const Vector3 right = normalized(at.binormal);
    const Vector3 up = normalized(at.normal);
    const auto place = [&](double across, double along, double height) {
        return at.position + right * across + forward * along + up * height;
    };
    const Vector3 back{-forward.x, -forward.y, -forward.z};
    constexpr double front = -depth * 0.5;
    constexpr double rear = depth * 0.5;
    board(shape,
          {place(-half, front, bottom), place(half, front, bottom), place(-half, front, top),
           place(half, front, top)},
          back, 0.0, 1.0);
    board(shape,
          {place(half, rear, bottom), place(-half, rear, bottom), place(half, rear, top),
           place(-half, rear, top)},
          forward, 0.0, 1.0);
    for (const int side : {-1, 1}) {
        const double middle = side * (half - pillar * 0.5);
        const double inner = middle - side * pillar * 0.5;
        const double a = middle - pillar * 0.5;
        const double b = middle + pillar * 0.5;
        board(shape,
              {place(inner, front, -0.1), place(inner, rear, -0.1), place(inner, front, top),
               place(inner, rear, top)},
              right * -side, 0.0, 0.08);
        board(shape,
              {place(a, front, -0.1), place(b, front, -0.1), place(a, front, top), place(b, front, top)},
              back, 0.0, 0.08);
    }
}

/// Where the cars line up for the start's lights
double startLights(const Track& track) {
    const auto& grid = track.data().grid;
    // On a circuit whose first car stands past the line; elsewhere the cars stand just short of it
    if (!grid.empty() && grid[0].s > 0.0 && grid[0].s < track.length() * 0.5)
        return std::fmod(grid[0].s + 26.0, track.length());
    return 14.0;
}

} // namespace

Model makeTrackScenery(const Track& track, TrackPictures pictures) {
    Builder out;
    Material asphalt =
        painted("Road", 0.68, 0.08, out.texture(std::move(pictures.road), Wrap::Clamp, Wrap::Repeat));
    asphalt.doubleSided = true;
    asphalt.road = true;
    out.add(road(track), std::move(asphalt));

    auto [light, dark] = startLine(track.samples()[0]);
    out.add(std::move(light), plain("Start line, light", 0.55, {0.96, 0.96, 0.96, 1.0}));
    out.add(std::move(dark), plain("Start line, dark", 0.55, {0.08, 0.08, 0.08, 1.0}));

    const auto slick = [](Material m) {
        m.wet = WetKind::Paint;
        return m;
    };
    out.add(runoff(track),
            slick(painted("Run-off", 0.62, 0.04,
                          out.texture(std::move(pictures.runoff), Wrap::Clamp, Wrap::Repeat))));
    // #dc2626 and #f8fafc, as linear light
    auto [red, white] = kerbs(track);
    out.add(std::move(red), slick(plain("Kerbs, red", 0.45, {0.715694, 0.019382, 0.019382, 1.0})));
    out.add(std::move(white), slick(plain("Kerbs, white", 0.45, {0.938686, 0.955973, 0.973445, 1.0})));
    out.add(grass(track),
            painted("Grass", 0.95, 0.0, out.texture(std::move(pictures.grass), Wrap::Repeat, Wrap::Repeat)));

    Shape boards;
    barriers(boards, track);
    for (const double s : {startLights(track) + 0.85, track.length() * 0.42, track.length() * 0.72})
        bridge(boards, track.sampleAt(s));
    Material board =
        painted("Boards", 0.48, 0.06, out.texture(std::move(pictures.boards), Wrap::Repeat, Wrap::Clamp));
    board.doubleSided = true;
    out.add(std::move(boards), std::move(board));
    return std::move(out.model);
}

} // namespace lcd
