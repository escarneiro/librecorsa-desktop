#include "content/formula_car.hpp"

#include "content/clip.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace lcd {

namespace {

constexpr Matrix kIdentity{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};

using Json = nlohmann::json;

/// Its corners by their names in nodes, in the order of CarPose::wheels
constexpr std::array<std::string_view, kWheels> kSides{"LF", "RF", "LR", "RR"};

/// No darker than this, or the weave wouldn't show (CARBON_BASE_FLOOR)
constexpr double kLeastCarbon = 0.015;
constexpr std::array<std::string_view, 4> kCarbon{"EXT_carbon", "EXT_carbon_caliper", "EXT_black_s",
                                                  "INT_sw_2026_carbon"};

/// A wishbone with its outer end nearer to its hinge than this only turns (m)
constexpr double kNoReach = 0.01;

Json notesOf(const Node& node) {
    return node.extras.empty() ? Json() : Json::parse(node.extras, nullptr, false);
}

std::optional<Matrix> matrixIn(const Json& notes, const char* name) {
    if (!notes.is_object())
        return std::nullopt;
    const auto found = notes.find(name);
    if (found == notes.end() || !found->is_array() || found->size() != 16)
        return std::nullopt;
    Matrix out;
    for (std::size_t i = 0; i < 16; i++) {
        if (!(*found)[i].is_number())
            return std::nullopt;
        out[i] = (*found)[i].get<double>();
    }
    return out;
}

void dressMaterial(Material& m) {
    if (std::ranges::find(kPaintZones, m.name) != kPaintZones.end()) {
        // Seen only until a livery is on it
        m.roughness = 0.34;
        m.metallic = 0.18;
        m.specular = 0.18;
        m.clearcoat = 0.12;
        m.clearcoatRoughness = 0.15;
    } else if (std::ranges::find(kCarbon, m.name) != kCarbon.end()) {
        for (std::size_t i = 0; i < 3; i++)
            m.baseColor[i] = std::max(m.baseColor[i], kLeastCarbon);
        m.roughness = 0.32;
        m.metallic = 0.1;
        m.clearcoat = 0.2;
        m.clearcoatRoughness = 0.2;
        m.finish.woven = true;
    } else if (m.name == "mirror_1" || m.name == "mirror_2") {
        m.baseColor = {0.78, 0.80, 0.83, 1.0};
        m.metallic = 1.0;
        m.roughness = 0.04;
        m.finish.liftedMirror = true;
    } else if (m.name == "EXT_clearled_security") {
        // 0x2a0000, and 0xff1100 at 10
        m.baseColor = {0.0231534, 0.0, 0.0, 1.0};
        m.emissive = {10.0, 0.0560539, 0.0};
    }
}

/// A picture of one colour (linear), which a livery's may take the place of
std::size_t addColour(Model& model, const std::array<double, 4>& colour) {
    const auto stored = [](double v) {
        const double s = v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
        return static_cast<std::uint8_t>(std::lround(std::clamp(s, 0.0, 1.0) * 255.0));
    };
    Image one;
    one.width = one.height = 1;
    one.pixels = {stored(colour[0]), stored(colour[1]), stored(colour[2]), 255};
    model.images.push_back(std::move(one));
    Texture texture;
    texture.image = model.images.size() - 1;
    model.textures.push_back(texture);
    return model.textures.size() - 1;
}

/// From one way to another, the short turn (Three.js's `setFromUnitVectors`)
Quaternion turnBetween(const Vector3& from, const Vector3& to) {
    const double r = dot(from, to) + 1.0;
    if (r < 1e-8)
        return normalized(std::abs(from.x) > std::abs(from.z) ? Quaternion{-from.y, from.x, 0.0, 0.0}
                                                              : Quaternion{0.0, -from.z, from.y, 0.0});
    const Vector3 c = cross(from, to);
    return normalized(Quaternion{c.x, c.y, c.z, r});
}

} // namespace

void paintPlain(Model& model, std::size_t material) {
    const std::size_t picture = addColour(model, model.materials[material].baseColor);
    model.materials[material].baseColorTexture = picture;
    model.materials[material].baseColor = {1.0, 1.0, 1.0, 1.0};
}

bool isFormulaCar(const Model& model) {
    const auto has = [&](std::string_view name) {
        return std::ranges::find(model.nodes, name, &Node::name) != model.nodes.end();
    };
    return has("LC26") && (has("STEER_BASE") || has("STEER"));
}

void dressFormula(Model& model, std::span<const Material> plain) {
    if (!isFormulaCar(model))
        return;
    for (std::size_t i = 0; i < plain.size() && i < model.materials.size(); i++) {
        // The web leaves them as they are, but for what dust and rain do to them
        const CarFinish finish = model.materials[i].finish;
        Material& m = model.materials[i] = plain[i];
        m.finish.surface = finish.surface;
        m.finish.dirties = finish.dirties;
        dressMaterial(m);
    }
    for (Node& node : model.nodes) {
        if (node.name == "STEER_BASE")
            node.name = "STEER";
        else if (node.name.starts_with("SUSP_"))
            node.name = "HUB_" + node.name.substr(5);
        const std::optional<Matrix> shut = matrixIn(notesOf(node), "aeroClosed");
        if (!shut || !node.mesh || !node.children.empty())
            continue;
        // A mesh of its own, and no other node's
        Mesh moved = model.meshes[*node.mesh];
        const Quaternion turn = takenApart(*shut).turn;
        for (MeshPart& part : moved.parts) {
            part.geometry.clear();
            for (Vertex& v : part.vertices) {
                const auto single = [](const Vector3& at) {
                    return std::array{static_cast<float>(at.x), static_cast<float>(at.y),
                                      static_cast<float>(at.z)};
                };
                v.position = single(transformed({v.position[0], v.position[1], v.position[2]}, *shut));
                v.normal = single(rotated({v.normal[0], v.normal[1], v.normal[2]}, turn));
            }
        }
        model.meshes.push_back(std::move(moved));
        node.mesh = model.meshes.size() - 1;
        node.local = kIdentity;
    }
}

WingFlaps::WingFlaps(const Model& model) {
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        const Json notes = notesOf(model.nodes[n]);
        const std::optional<Matrix> shut = matrixIn(notes, "aeroClosed");
        const std::optional<Matrix> open = matrixIn(notes, "aeroOpen");
        if (shut && open)
            flaps_.push_back({.node = n,
                              .rear = !model.nodes[n].name.starts_with("FRONT"),
                              .shut = takenApart(*shut),
                              .open = takenApart(*open),
                              .fromCar = inverted(*shut)});
    }
}

void WingFlaps::pose(const std::array<double, 2>& open, std::vector<CarDriver::Posed>& out) const {
    for (const Flap& flap : flaps_) {
        const double share = std::clamp(open[flap.rear ? 1 : 0], 0.0, 1.0);
        const Vector3 at = flap.shut.position + (flap.open.position - flap.shut.position) * share;
        out.push_back({flap.node, multiply(placement(at, slerped(flap.shut.turn, flap.open.turn, share)),
                                           flap.fromCar)});
    }
}

SuspensionArms::SuspensionArms(const Model& model) {
    const std::vector<Matrix> world = model.worldMatrices();
    std::array<std::optional<Vector3>, kWheels> centres;
    for (std::size_t n = 0; n < model.nodes.size(); n++)
        for (std::size_t i = 0; i < kWheels; i++)
            if (model.nodes[n].name == "WHEEL_" + std::string(kSides[i]))
                centres[i] = Vector3{world[n][12], world[n][13], world[n][14]};
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        const Node& node = model.nodes[n];
        if (!node.name.starts_with("ARM_"))
            continue;
        const Json notes = notesOf(node);
        const auto side = std::ranges::find(kSides, std::string_view(node.name).substr(4, 2));
        if (side == kSides.end() || !notes.is_object() || !notes.contains("arm"))
            continue;
        const auto wheel = static_cast<std::size_t>(side - kSides.begin());
        const Json& said = notes["arm"];
        if (!centres[wheel] || !said.is_object() || !said.contains("tip") || !said["tip"].is_array() ||
            said["tip"].size() != 3 ||
            std::ranges::any_of(said["tip"], [](const Json& v) { return !v.is_number(); }))
            continue;
        const Vector3 tip{said["tip"][0].get<double>(), said["tip"][1].get<double>(),
                          said["tip"][2].get<double>()};
        const Matrix toParent = node.parent ? inverted(world[*node.parent]) : kIdentity;
        const Placement rest = takenApart(node.local);
        Arm arm{};
        arm.node = n;
        const Json kind = said.value("kind", Json("link"));
        arm.kind = kind == "wishbone" ? Kind::Wishbone : kind == "trackrod" ? Kind::TrackRod : Kind::Link;
        arm.wheel = wheel;
        arm.tip = tip - *centres[wheel];
        arm.root = rest.position;
        arm.rest = rest.turn;
        arm.reach = transformed(tip, toParent) - arm.root;
        arm.length = std::sqrt(dot(arm.reach, arm.reach));
        arm.hinge = rotated({0.0, 0.0, 1.0}, arm.rest);
        arm.along = dot(arm.reach, arm.hinge);
        arm.across = arm.reach - arm.hinge * arm.along;
        arm.tipX = rotated(arm.reach, inverted(arm.rest)).x;
        if (arm.length > 1e-6)
            arms_.push_back(arm);
    }
}

void SuspensionArms::pose(const std::array<Hub, kWheels>& hubs, const Matrix& toBody,
                          std::vector<CarDriver::Posed>& out) const {
    for (const Arm& arm : arms_) {
        const Hub& hub = hubs[arm.wheel];
        Vector3 tip = arm.tip;
        if (arm.kind == Kind::TrackRod)
            tip = rotated(tip, aroundAxis({0.0, 1.0, 0.0}, hub.steer));
        Vector3 reach = transformed(hub.place + tip, toBody) - arm.root;
        if (arm.kind == Kind::Wishbone) {
            const double along = dot(reach, arm.hinge);
            const Vector3 across = reach - arm.hinge * along;
            const double angle =
                std::atan2(dot(cross(arm.across, across), arm.hinge), dot(arm.across, across));
            const Quaternion turn = aroundAxis(arm.hinge, angle) * arm.rest;
            if (std::abs(arm.tipX) <= kNoReach) {
                out.push_back({arm.node, placement(arm.root, turn)});
                continue;
            }
            // Nothing at the hinge, all of it at the outer end
            const double wider = std::sqrt(dot(across, across) / dot(arm.across, arm.across));
            Matrix shear = kIdentity;
            shear[2] = (along - arm.along) / arm.tipX;
            out.push_back({arm.node, multiply(placement(arm.root, turn, {wider, 1.0, 1.0}), shear)});
            continue;
        }
        double length = std::sqrt(dot(reach, reach));
        Vector3 root = arm.root;
        if (arm.kind == Kind::TrackRod) {
            // The rack moves its inner end across the car by what keeps the rod its length
            const double span = arm.length * arm.length - reach.y * reach.y - reach.z * reach.z;
            if (span > 0.0) {
                const double shift = reach.x - std::copysign(std::sqrt(span), arm.reach.x);
                root.x += shift;
                reach.x -= shift;
                length = arm.length;
            }
        }
        if (length < 1e-6)
            continue;
        out.push_back(
            {arm.node,
             placement(root, turnBetween(arm.reach * (1.0 / arm.length), reach * (1.0 / length)) * arm.rest,
                       {1.0, 1.0, length / arm.length})});
    }
}

} // namespace lcd
