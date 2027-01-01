#include "content/car_look.hpp"

#include "content/car_rig.hpp"

#include "core/matrix.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;
using Place = std::array<float, 2>;

double numberIn(const Json& value, const std::string& where, double low, double high) {
    if (!value.is_number())
        throw std::runtime_error(where + " must be a number");
    const double number = value.get<double>();
    if (!(number >= low && number <= high))
        throw std::runtime_error(where + " is out of range");
    return number;
}

double numberAt(const Json& from, const char* key, const std::string& where, double low, double high) {
    const std::string at = where + "." + key;
    if (!from.is_object() || !from.contains(key))
        throw std::runtime_error(at + " is missing");
    return numberIn(from.at(key), at, low, high);
}

/// Of the triangle's corners in the picture, moved into its 0 to 1
struct Corners {
    std::array<double, 3> x{};
    std::array<double, 3> y{};
};

Corners cornersOf(std::span<const Place> places, std::size_t triangle, bool shifted) {
    Corners out;
    for (std::size_t i = 0; i < 3; i++) {
        out.x[i] = double{places[triangle * 3 + i][0]};
        out.y[i] = double{places[triangle * 3 + i][1]};
    }
    if (shifted) {
        const double left = std::floor(std::ranges::min(out.x));
        const double top = std::floor(std::ranges::min(out.y));
        for (std::size_t i = 0; i < 3; i++) {
            out.x[i] -= left;
            out.y[i] -= top;
        }
    }
    return out;
}

bool inside(double px, double py, const Corners& c) {
    // A triangle without an area holds no point
    if (std::abs((c.x[1] - c.x[0]) * (c.y[2] - c.y[0]) - (c.x[2] - c.x[0]) * (c.y[1] - c.y[0])) <= 1e-12)
        return false;
    bool less = false;
    bool more = false;
    for (std::size_t i = 0; i < 3; i++) {
        const std::size_t next = (i + 1) % 3;
        const double side = (px - c.x[next]) * (c.y[i] - c.y[next]) - (c.x[i] - c.x[next]) * (py - c.y[next]);
        less = less || side < 0.0;
        more = more || side > 0.0;
    }
    return !(less && more);
}

double distanceToEdges(double px, double py, const Corners& c) {
    double nearest = INFINITY;
    for (std::size_t i = 0; i < 3; i++) {
        const std::size_t next = (i + 1) % 3;
        const double dx = c.x[next] - c.x[i];
        const double dy = c.y[next] - c.y[i];
        const double length = dx * dx + dy * dy;
        const double t =
            length > 0.0 ? std::clamp(((px - c.x[i]) * dx + (py - c.y[i]) * dy) / length, 0.0, 1.0) : 0.0;
        nearest = std::min(nearest, std::hypot(px - c.x[i] - t * dx, py - c.y[i] - t * dy));
    }
    return nearest;
}

} // namespace

CarLook carLookOf(std::string_view text) {
    const Json json = Json::parse(text, nullptr, false);
    if (!json.is_object())
        throw std::runtime_error("look must be an object");
    CarLook out;
    if (json.contains("lamps")) {
        const Json& from = json.at("lamps");
        const std::string at = "look.lamps";
        LampPlan& plan = out.lamps.emplace();
        plan.halfWidth = numberAt(from, "halfWidth", at, 0.0, 3.0);
        plan.height = numberAt(from, "height", at, 0.0, 3.0);
        plan.frontAt = numberAt(from, "frontAt", at, 0.0, 8.0);
        plan.flare = numberAt(from, "flare", at, 0.0, 3.0);
        plan.rearFlare = numberAt(from, "rearFlare", at, 0.0, 3.0);
        for (const Json& lamp : from.value("rear", Json::array())) {
            if (!lamp.is_array() || lamp.size() != 4)
                throw std::runtime_error(at + ".rear must have four numbers for each lamp");
            std::array<double, 4>& to = plan.rear.emplace_back();
            for (std::size_t i = 0; i < 4; i++)
                to[i] = numberIn(lamp[i], at + ".rear", -8.0, 8.0);
        }
        for (const Json& island : from.value("islands", Json::array())) {
            if (!island.is_array() || island.size() < 2 || island.size() > 3)
                throw std::runtime_error(at + ".islands must have two or three numbers each");
            plan.islands.push_back(
                {numberIn(island[0], at + ".islands", 0.0, 1.0),
                 numberIn(island[1], at + ".islands", 0.0, 1.0),
                 island.size() > 2 ? numberIn(island[2], at + ".islands", 0.0, 1.0) : 1.0});
        }
    }
    if (json.contains("overWheel")) {
        const Json& from = json.at("overWheel");
        const std::string at = "look.overWheel";
        const Json place = from.is_object() ? from.value("fromEye", Json()) : Json();
        if (!place.is_array() || place.size() != 3)
            throw std::runtime_error(at + ".fromEye must be three numbers");
        out.overWheel = CarLook::OverWheel{{numberIn(place[0], at + ".fromEye", -2.0, 2.0),
                                            numberIn(place[1], at + ".fromEye", -2.0, 2.0),
                                            numberIn(place[2], at + ".fromEye", -2.0, 2.0)},
                                           numberAt(from, "pitchDeg", at, -80.0, 80.0),
                                           numberAt(from, "fov", at, 10.0, 120.0)};
    }
    const auto three = [](const Json& from, const char* key, const std::string& at) {
        const Json place = from.is_object() ? from.value(key, Json()) : Json();
        if (!place.is_array() || place.size() != 3)
            throw std::runtime_error(at + "." + key + " must be three numbers");
        const std::string where = at + "." + key;
        return Vector3{numberIn(place[0], where, -10.0, 10.0), numberIn(place[1], where, -10.0, 10.0),
                       numberIn(place[2], where, -10.0, 10.0)};
    };
    const auto word = [](const Json& from, const std::string& at) {
        if (!from.is_string() || from.get_ref<const std::string&>().empty())
            throw std::runtime_error(at + " must be a name");
        return from.get<std::string>();
    };
    if (json.contains("cockpit")) {
        const Json& from = json.at("cockpit");
        const std::string at = "look.cockpit";
        out.cockpit =
            CarLook::Cockpit{three(from, "fromWheel", at), numberAt(from, "pitchDeg", at, -80.0, 80.0),
                             numberAt(from, "fov", at, 10.0, 120.0)};
    }
    if (json.contains("wheelPage")) {
        const Json& from = json.at("wheelPage");
        const std::string at = "look.wheelPage";
        const Json hides = from.is_object() ? from.value("hides", Json::array()) : Json();
        if (!hides.is_array())
            throw std::runtime_error(at + ".hides must be a list of names");
        CarLook::WheelPage& page = out.wheelPage.emplace();
        page.screen = word(from.value("screen", Json()), at + ".screen");
        for (const Json& name : hides)
            page.hides.push_back(word(name, at + ".hides"));
    }
    if (json.contains("mendedGlass"))
        out.mendedGlass = word(json.at("mendedGlass"), "look.mendedGlass");
    if (json.contains("wiper")) {
        const Json& from = json.at("wiper");
        const std::string at = "look.wiper";
        out.wiper = CarLook::Wiper{
            .material = word(from.is_object() ? from.value("material", Json()) : Json(), at + ".material"),
            .low = three(from, "low", at),
            .high = three(from, "high", at),
            .pivot = three(from, "pivot", at),
            .from = three(from, "from", at),
            .to = three(from, "to", at)};
        if (!(length(out.wiper->from) > 0.0 && length(out.wiper->to) > 0.0))
            throw std::runtime_error(at + " needs two directions");
    }
    if (json.contains("cockpitForward"))
        out.cockpitForward = numberIn(json.at("cockpitForward"), "look.cockpitForward", -1.0, 1.0);
    return out;
}

namespace {

/// Of all that hangs from a node, in the model
std::optional<Vector3> middleOf(const Model& model, const char* name) {
    const std::vector<Matrix> worlds = model.worldMatrices();
    Vector3 low{INFINITY, INFINITY, INFINITY};
    Vector3 high{-INFINITY, -INFINITY, -INFINITY};
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        bool hangs = false;
        for (std::optional<std::size_t> at = n; at && !hangs; at = model.nodes[*at].parent)
            hangs = model.nodes[*at].name == name;
        if (!hangs || !model.nodes[n].mesh)
            continue;
        for (const MeshPart& part : model.meshes[*model.nodes[n].mesh].parts)
            for (const std::uint32_t i : part.indices) {
                const auto& [x, y, z] = part.vertices[i].position;
                const Vector3 p = transformed({x, y, z}, worlds[n]);
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            }
    }
    if (!(low.x <= high.x))
        return std::nullopt;
    return (low + high) * 0.5;
}

/// Takes the wiper's triangles out of a part that has more, and lays them down
MeshPart laidDown(MeshPart& part, const CarLook::Wiper& wiper) {
    const auto inBox = [&](std::uint32_t i) {
        const auto& [x, y, z] = part.vertices[i].position;
        return x >= wiper.low.x && x <= wiper.high.x && y >= wiper.low.y && y <= wiper.high.y &&
               z >= wiper.low.z && z <= wiper.high.z;
    };
    MeshPart out;
    out.material = part.material;
    const Vector3 from = normalized(wiper.from);
    const Vector3 to = normalized(wiper.to);
    const Vector3 across = cross(from, to);
    const double sine = length(across);
    if (!(sine > 0.0))
        return out;
    const Vector3 axis = across * (1.0 / sine);
    const double cosine = dot(from, to);
    const auto laid = [&](const std::array<float, 3>& v, const Vector3& about) {
        const Vector3 p = turned(Vector3{v[0], v[1], v[2]} - about, axis, cosine, sine) + about;
        return std::array{static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
    };
    std::map<std::uint32_t, std::uint32_t> taken;
    std::vector<std::uint32_t> kept;
    for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
        const auto corners = std::span(part.indices).subspan(i, 3);
        if (!std::ranges::all_of(corners, inBox)) {
            kept.insert(kept.end(), corners.begin(), corners.end());
            continue;
        }
        for (const std::uint32_t corner : corners) {
            const auto [its, isNew] =
                taken.try_emplace(corner, static_cast<std::uint32_t>(out.vertices.size()));
            if (isNew) {
                Vertex v = part.vertices[corner];
                v.position = laid(v.position, wiper.pivot);
                v.normal = laid(v.normal, {});
                out.vertices.push_back(v);
            }
            out.indices.push_back(its->second);
        }
    }
    part.indices = std::move(kept);
    return out;
}

/// A node of its own for the wiper, so that it can be swept (content/car_wipers)
void takeWiperOut(Model& model, const CarLook::Wiper& wiper) {
    const std::size_t nodes = model.nodes.size();
    for (std::size_t n = 0; n < nodes; n++) {
        if (!model.nodes[n].mesh)
            continue;
        Mesh own{"WIPER", {}, {}};
        for (MeshPart& part : model.meshes[*model.nodes[n].mesh].parts) {
            if (!part.material || model.materials[*part.material].name != wiper.material)
                continue;
            MeshPart its = laidDown(part, wiper);
            if (its.indices.empty())
                continue;
            part.geometry.clear();
            own.parts.push_back(std::move(its));
        }
        if (own.parts.empty())
            continue;
        Node node;
        node.name = "WIPER";
        node.local = placement({}, {});
        node.parent = n;
        node.mesh = model.meshes.size();
        model.meshes.push_back(std::move(own));
        model.nodes[n].children.push_back(model.nodes.size());
        model.nodes.push_back(std::move(node));
    }
}

/// Turns the triangles that face the driver's eye round
void faceOut(MeshPart& part, const Vector3& eye) {
    const auto at = [&](std::uint32_t i) {
        const auto& [x, y, z] = part.vertices[i].position;
        return Vector3{x, y, z};
    };
    for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
        const Vector3 a = at(part.indices[i]);
        const Vector3 facing = cross(at(part.indices[i + 1]) - a, at(part.indices[i + 2]) - a);
        if (!(dot(facing, a - eye) < 0.0))
            continue;
        // Corners of its own: the others' normals stay
        for (std::size_t k = 0; k < 3; k++) {
            Vertex corner = part.vertices[part.indices[i + k]];
            for (float& n : corner.normal)
                n = -n;
            part.indices[i + k] = static_cast<std::uint32_t>(part.vertices.size());
            part.vertices.push_back(corner);
        }
        std::swap(part.indices[i + 1], part.indices[i + 2]);
    }
}

/// Leaves out each triangle that lies on one before it
void thinOut(MeshPart& part) {
    // Corners closer than this are one (m)
    constexpr double kNear = 2e-4;
    std::set<std::array<std::array<double, 3>, 3>> there;
    std::vector<std::uint32_t> kept;
    for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
        std::array<std::array<double, 3>, 3> corners{};
        for (std::size_t k = 0; k < 3; k++)
            for (std::size_t axis = 0; axis < 3; axis++)
                corners[k][axis] =
                    std::floor(double{part.vertices[part.indices[i + k]].position[axis]} / kNear + 0.5);
        std::ranges::sort(corners);
        if (there.insert(corners).second)
            kept.insert(kept.end(), {part.indices[i], part.indices[i + 1], part.indices[i + 2]});
    }
    part.indices = std::move(kept);
}

} // namespace

void wearLook(Model& model, const CarLook& look) {
    const auto note = [&](const auto& write) {
        for (Node& node : model.nodes) {
            if (node.name != "CAR")
                continue;
            Json notes = Json::parse(node.extras, nullptr, false);
            if (!notes.is_object())
                notes = Json::object();
            write(notes);
            node.extras = notes.dump();
        }
    };
    if (look.cockpit)
        if (const std::optional<Vector3> wheel = middleOf(model, "STEER")) {
            const Vector3 eye = *wheel + look.cockpit->fromWheel;
            note([&](Json& notes) {
                if (!notes["cameras"].is_object())
                    notes["cameras"] = Json::object();
                notes["cameras"]["cockpit"] = {{"pos", {eye.x, eye.y, eye.z}},
                                               {"pitchDeg", look.cockpit->pitchDeg},
                                               {"fov", look.cockpit->fieldOfViewDeg}};
            });
        }
    if (look.wiper) {
        takeWiperOut(model, *look.wiper);
        // As the converter names a car's wipers
        note([](Json& notes) {
            if (!notes["extFx"].is_object())
                notes["extFx"] = {{"version", 1}};
            notes["extFx"]["windscreen"]["wiperNodes"] = {"WIPER"};
        });
    }
    for (Mesh& mesh : model.meshes)
        for (MeshPart& part : mesh.parts) {
            if (!part.material)
                continue;
            const std::string& name = model.materials[*part.material].name;
            if (!look.mendedGlass.empty() && name == look.mendedGlass) {
                if (const std::optional<CarEye> eye = eyeOf(model, "cockpit"))
                    faceOut(part, eye->position);
                thinOut(part);
                part.geometry.clear();
            }
        }
}

std::vector<float> islandGlow(std::span<const Place> places, std::span<const LampIsland> islands) {
    const std::size_t triangles = places.size() / 3;
    std::vector<std::size_t> joined(triangles);
    std::iota(joined.begin(), joined.end(), std::size_t{0});
    const auto pieceOf = [&](std::size_t at) {
        while (joined[at] != at) {
            joined[at] = joined[joined[at]];
            at = joined[at];
        }
        return at;
    };
    // Corners this close are one
    constexpr double kSteps = 4096.0;
    std::map<std::pair<double, double>, std::size_t> first;
    for (std::size_t i = 0; i < triangles * 3; i++) {
        const std::pair corner{std::floor(double{places[i][0]} * kSteps + 0.5),
                               std::floor(double{places[i][1]} * kSteps + 0.5)};
        const auto [there, isNew] = first.try_emplace(corner, i / 3);
        if (!isNew)
            joined[pieceOf(there->second)] = pieceOf(i / 3);
    }
    std::vector<float> ofPiece(triangles, -1.0f);
    for (const LampIsland& island : islands)
        for (std::size_t t = 0; t < triangles; t++)
            // As it lies, or moved into the picture's 0 to 1
            if (inside(island.u, island.v, cornersOf(places, t, false)) ||
                inside(island.u, island.v, cornersOf(places, t, true))) {
                float& glow = ofPiece[pieceOf(t)];
                glow = std::max({glow, 0.0f, static_cast<float>(island.glow)});
            }
    std::vector<float> out(triangles);
    for (std::size_t t = 0; t < triangles; t++)
        out[t] = ofPiece[pieceOf(t)];
    return out;
}

std::optional<Image> islandMask(std::span<const Place> places, std::span<const LampIsland> islands,
                                int size) {
    const std::vector<float> glow = islandGlow(places, islands);
    if (std::ranges::none_of(glow, [](float g) { return g >= 0.0f; }))
        return std::nullopt;
    Image out;
    out.width = out.height = size;
    out.pixels.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4, 0);
    for (std::size_t i = 3; i < out.pixels.size(); i += 4)
        out.pixels[i] = 255;
    // A little over its edge, so that no dark line shows where two meet
    constexpr double kEdge = 0.75;
    for (std::size_t t = 0; t < glow.size(); t++) {
        if (glow[t] < 0.0f)
            continue;
        const auto level =
            static_cast<std::uint8_t>(std::lround(255.0 * std::clamp(double{glow[t]}, 0.0, 1.0)));
        Corners c = cornersOf(places, t, true);
        for (std::size_t i = 0; i < 3; i++) {
            c.x[i] *= size;
            c.y[i] *= size;
        }
        const auto from = [&](const std::array<double, 3>& along) {
            return static_cast<int>(
                std::clamp(std::floor(std::ranges::min(along) - kEdge), 0.0, double(size)));
        };
        const auto to = [&](const std::array<double, 3>& along) {
            return static_cast<int>(
                std::clamp(std::ceil(std::ranges::max(along) + kEdge), 0.0, double(size)));
        };
        for (int y = from(c.y); y < to(c.y); y++)
            for (int x = from(c.x); x < to(c.x); x++)
                if (inside(x + 0.5, y + 0.5, c) || distanceToEdges(x + 0.5, y + 0.5, c) <= kEdge) {
                    const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
                                            static_cast<std::size_t>(x)) *
                                           4;
                    std::fill_n(out.pixels.begin() + static_cast<std::ptrdiff_t>(at), 3, level);
                }
    }
    return out;
}

} // namespace lcd
