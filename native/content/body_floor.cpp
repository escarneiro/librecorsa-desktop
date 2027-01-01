#include "content/body_floor.hpp"

#include "content/extfx_values.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace lcd {

namespace {

/// Of a level triangle's direction, upwards: up to some 26 degrees
constexpr double kLevel = 0.9;
/// The floor is the lowest this much of it: a strake or a duct's edge below doesn't count (m²)
constexpr double kEnough = 0.1;
/// Triangles are taken apart into pieces of this size, as a long leaning one has many heights (m²)
constexpr double kPiece = 0.002;
constexpr double kMostCuts = 16.0;
/// A body noted to stand further than this from its place in the model is a mistake (m)
constexpr double kMostRise = 0.25;

std::optional<std::size_t> find(const Model& model, std::string_view name) {
    const auto found = std::ranges::find(model.nodes, name, &Node::name);
    if (found == model.nodes.end())
        return std::nullopt;
    return static_cast<std::size_t>(found - model.nodes.begin());
}

bool isBelow(const Model& model, std::size_t node, std::size_t ancestor) {
    for (std::optional<std::size_t> at = node; at; at = model.nodes[*at].parent)
        if (*at == ancestor)
            return true;
    return false;
}

/// As the web version, which keeps them in 32 bits
Vector3 placed(const Vertex& vertex, const Matrix& place) {
    const Vector3 at = transformed({vertex.position[0], vertex.position[1], vertex.position[2]}, place);
    return {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)};
}

/// The level pieces between two places along the car
struct Pieces {
    double front;
    double rear;
    /// The physics' floor there: its height at the rear, and how much it rises forwards
    double floorHeight;
    double floorSlope;
    /// Height over that floor and area
    std::vector<std::pair<double, double>> all;

    void add(const Vector3& a, const Vector3& b, const Vector3& c) {
        if (std::max({a.z, b.z, c.z}) < rear || std::min({a.z, b.z, c.z}) > front)
            return;
        const Vector3 normal = cross(b - a, c - a);
        const double size = length(normal);
        // Written so that damaged numbers fail it too
        if (!(size > 0.0 && std::abs(normal.y) >= kLevel * size))
            return;
        const double flat = 0.5 * std::abs(normal.y);
        const double cuts = std::clamp(std::ceil(std::sqrt(flat / kPiece)), 1.0, kMostCuts);
        const double area = flat / (cuts * cuts);
        // The middle of a piece, as shares of the way from `a` to `b` and to `c`
        const auto piece = [&](double s, double t) {
            const double z = a.z + (b.z - a.z) * s + (c.z - a.z) * t;
            if (z >= rear && z <= front)
                all.emplace_back(a.y + (b.y - a.y) * s + (c.y - a.y) * t -
                                     (floorHeight + floorSlope * (z - rear)),
                                 area);
        };
        for (double i = 0.0; i < cuts; i++)
            for (double j = 0.0; j < cuts - i; j++) {
                piece((i + 1.0 / 3.0) / cuts, (j + 1.0 / 3.0) / cuts);
                if (j < cuts - i - 1.0)
                    piece((i + 2.0 / 3.0) / cuts, (j + 2.0 / 3.0) / cuts);
            }
    }
};

} // namespace

std::optional<double> floorGap(const Model& model, const CarData& car) {
    const auto body = find(model, "BODY");
    const auto front = find(model, "WHEEL_LF");
    const auto rear = find(model, "WHEEL_LR");
    if (!body || !front || !rear)
        return std::nullopt;
    const std::vector<Matrix> world = model.worldMatrices();
    // A map of lift and drag reads its heights at two pickups, which may not be at one height
    const AeroData& aero = car.aero;
    const double frontFloor = aero.map ? aero.map->frontPickup : aero.floorHeight;
    const double rearFloor = aero.map ? aero.map->rearPickup : aero.floorHeight;
    Pieces pieces{.front = world[*front][14],
                  .rear = world[*rear][14],
                  .floorHeight = car.chassis.gravityHeight + rearFloor,
                  .floorSlope = aero.map ? (frontFloor - rearFloor) / car.chassis.wheelbase : 0.0,
                  .all = {}};
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        if (!model.nodes[n].mesh || !isBelow(model, n, *body))
            continue;
        for (const MeshPart& part : model.meshes[*model.nodes[n].mesh].parts)
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3)
                pieces.add(placed(part.vertices[part.indices[i]], world[n]),
                           placed(part.vertices[part.indices[i + 1]], world[n]),
                           placed(part.vertices[part.indices[i + 2]], world[n]));
    }
    std::ranges::sort(pieces.all);
    double area = 0.0;
    for (const auto& [height, size] : pieces.all) {
        area += size;
        if (area >= kEnough)
            return height;
    }
    return std::nullopt;
}

Matrix BodySeat::place() const {
    const double c = std::cos(tilt);
    const double s = std::sin(tilt);
    return {1.0,
            0.0,
            0.0,
            0.0, //
            0.0,
            c,
            -s,
            0.0, //
            0.0,
            s,
            c,
            0.0, //
            0.0,
            -drop - s * about,
            about - c * about,
            1.0};
}

BodySeat bodySeatOf(const Model& model, const CarData& car) {
    const nlohmann::json notes = carNotes(model, threeTree(model, ""));
    const auto front = find(model, "WHEEL_LF");
    const auto rear = find(model, "WHEEL_LR");
    if (const auto rest = notes.find("bodyRest"); rest != notes.end() && rest->is_object() && front && rear) {
        const auto rise = [&](const char* axle) {
            const auto one = rest->find(axle);
            return one != rest->end() && one->is_number() ? one->get<double>() : HUGE_VAL;
        };
        const std::vector<Matrix> world = model.worldMatrices();
        const double ahead = world[*front][14];
        const double behind = world[*rear][14];
        const double atFront = rise("front");
        const double atRear = rise("rear");
        if (std::abs(atFront) <= kMostRise && std::abs(atRear) <= kMostRise && ahead > behind)
            return {-(atFront + atRear) / 2.0, std::atan((atFront - atRear) / (ahead - behind)),
                    (ahead + behind) / 2.0};
    }
    return floorGap(model, car).value_or(0.0);
}

} // namespace lcd
