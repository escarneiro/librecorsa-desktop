#include "content/headlamps.hpp"

#include "content/car_signals.hpp"
#include "content/extfx_values.hpp"
#include "content/lamp_parts.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <numbers>
#include <string_view>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;
using Colour = std::array<double, 3>;

/// Linear, of 0xRRGGBB
Colour linearOf(std::uint32_t hex) {
    Colour out;
    for (std::size_t i = 0; i < 3; i++) {
        const double c = static_cast<double>((hex >> (16 - 8 * i)) & 0xff) / 255.0;
        out[i] = c < 0.04045 ? c * 0.0773993808 : std::pow(c * 0.9478672986 + 0.0521327014, 2.4);
    }
    return out;
}

constexpr std::uint32_t kTailRed = 0xff1e12;

/// What a class's cars have, from their centre of gravity's place on the ground (m)
struct Usual {
    bool front;
    double halfWidth, height, frontAt;
    double rearAt, rearHalfWidth, rearHeight;
    std::uint32_t colour;
    double intensity, range, angle, softness, aimSpread;
    double flare, rearFlare;
};

const Usual& usualOf(const std::string& classId) {
    static const Usual kPrototype{true, 0.64, 0.42, 2.25, -2.10, 0.64, 0.62, 0xf4f9ff,
                                  370,  280,  0.60, 0.60, 3.8,   0.32, 0.20};
    static const std::map<std::string, Usual, std::less<>> kClasses{
        {"f1", {false, 0.16, 0.6, 2.25, -2.31, 0, 0.31, 0xf4f8ff, 175, 175, 0.54, 0.62, 2.8, 0.20, 0.18}},
        {"gt3", {true, 0.72, 0.52, 2.08, -2.18, 0.60, 0.72, 0xf8fbff, 340, 260, 0.58, 0.62, 3.6, 0.32, 0.22}},
        {"hypercar", kPrototype},
        {"proto", kPrototype},
        {"stock",
         {true, 0.66, 0.62, 2.22, -2.30, 0.70, 0.80, 0xfff4dc, 300, 240, 0.58, 0.64, 3.4, 0.30, 0.22}},
        {"classic",
         {true, 0.58, 0.54, 1.98, -1.96, 0.54, 0.58, 0xffe4b0, 280, 225, 0.58, 0.64, 3.2, 0.28, 0.20}},
        {"road",
         {true, 0.54, 0.62, 1.70, -2.28, 0.60, 0.74, 0xfff0d4, 270, 220, 0.58, 0.66, 3.0, 0.28, 0.22}},
        {"fs", {false, 0.14, 0.45, 1.45, -1.40, 0, 0.35, 0xf4f8ff, 175, 175, 0.54, 0.62, 2.8, 0.14, 0.14}},
    };
    const auto found = kClasses.find(classId);
    return found == kClasses.end() ? kClasses.at("gt3") : found->second;
}

// A flash against the low beam
constexpr double kHighGain = 2.2;
constexpr double kHighReach = 1.6;
constexpr double kHighFlare = 2.4;
constexpr double kHighFlareGain = 7.0;

/// The beams start this much over the lamps (m), or a flat road would get next to nothing of them
constexpr double kBeamLift = 0.52;
/// The beam's shape (headlamp.glsl) takes much of the light away
constexpr double kBeamGain = 2.6;
constexpr double kBeamAngle = 0.95;
constexpr double kLeastSoftness = 0.72;
/// One light for both lamps
constexpr double kMergedGain = 1.85;
constexpr double kMergedAngle = 1.18;
// Where they are aimed (m)
constexpr double kLowAim = 90.0;
constexpr double kLowAimHeight = 0.18;
constexpr double kHighAim = 150.0;
constexpr double kHighAimRise = 0.75;

// How brightly the lamps' glass shines
constexpr double kGlassLow = 4.5;
constexpr double kGlassHigh = 10.0;
constexpr double kGlassLit = 3.0;
constexpr double kGlassPictured = 6.0;
constexpr double kGlassParts = 8.0;

// How a wet road mirrors the tail lamps, and the brake lamps
constexpr double kTailInRoad = 0.35;
constexpr double kBrakeInRoad = 1.3;
constexpr std::array<double, 3> kRedInRoad{1.0, 0.07, 0.035};
/// Nearer to the car's middle than this a lamp is on neither side (m)
constexpr double kMiddle = 0.05;

/// Farther along the car than this from its centre of gravity is its front, or its back (m)
constexpr double kEnds = 0.5;

bool isHeadlamp(const std::string& name) {
    static const std::regex kNames(
        "head_?light|front_?light|lamp_?front|hl_glass|light_?front|farol|scheinwerfer",
        std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
bool isSomeLamp(const std::string& name) {
    static const std::regex kNames("(?:^|_)lights?(?:_?\\d+)?$|interactive_lights",
                                   std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
bool isNoHeadlamp(const std::string& name) {
    static const std::regex kNames(
        "tail|brake|reverse|indicator|dash|wheel|steer|interior|clearled|glass|caliper|disc|"
        "drum|reflector",
        std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
bool isTailLamp(const std::string& name) {
    static const std::regex kNames("tail_?light|rear_?light|brake_?light|stop_?light|lamp_?rear",
                                   std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
bool isNoTailLamp(const std::string& name) {
    static const std::regex kNames(
        "head_?light|front_?light|reverse|indicator|amber|dash|wheel|steer|interior|clearled|"
        "glass|caliper|disc|drum|reflector",
        std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
/// The lights of its buttons and its screen are no lamps of the car's
bool onSteeringWheel(const Model& model, std::size_t node) {
    for (std::optional<std::size_t> at = node; at; at = model.nodes[*at].parent)
        if (model.nodes[*at].name == "STEER" || model.nodes[*at].name == "STEER_BASE")
            return true;
    return false;
}
bool isCover(const std::string& name) {
    static const std::regex kNames("(?:light|lamp)s?_?(?:glass|lens|cover)|lens",
                                   std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
bool isWindow(const std::string& name) {
    static const std::regex kNames("wind|screen|door|side_?glass|window|visor|mirror",
                                   std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}

/// With 1 for its strongest part; none for black
std::optional<Colour> hueOf(const Json& entry) {
    std::optional<Colour> out = threeIn(entry, "color");
    if (!out)
        return std::nullopt;
    for (double& c : *out)
        c = std::max(0.0, c);
    const double peak = std::ranges::max(*out);
    if (peak <= 1e-5)
        return std::nullopt;
    for (double& c : *out)
        c /= peak;
    return out;
}

bool touches(const LampBox& a, const LampBox& b) {
    return a.low.x <= b.high.x && a.high.x >= b.low.x && a.low.y <= b.high.y && a.high.y >= b.low.y &&
           a.low.z <= b.high.z && a.high.z >= b.low.z;
}

} // namespace

void Headlamps::placeFront(const std::vector<Place>& lamps) {
    double wide = 0.0;
    double apart = 0.0;
    Vector3 sum;
    const Place* left = nullptr;
    const Place* right = nullptr;
    for (const Place& lamp : lamps) {
        sum = sum + lamp.at;
        if (std::abs(lamp.at.x) > 0.05) {
            wide += std::abs(lamp.at.x);
            apart++;
        }
        if (lamp.at.x > 0.01 && (left == nullptr || lamp.at.x > left->at.x))
            left = &lamp;
        if (lamp.at.x < -0.01 && (right == nullptr || lamp.at.x < right->at.x))
            right = &lamp;
    }
    height_ = sum.y / static_cast<double>(lamps.size());
    front_ = sum.z / static_cast<double>(lamps.size());
    if (apart > 0.0)
        halfWidth_ = wide / apart;
    twins_ = {left != nullptr ? left->at : Vector3{halfWidth_, height_, front_},
              right != nullptr ? right->at : Vector3{-halfWidth_, height_, front_}};
    frontFlares_ = lamps;
    for (Place& lamp : frontFlares_)
        if (lamp.size <= 0.0)
            lamp.size = flareSize_;
}

void Headlamps::placeRear(const std::vector<Place>& lamps) {
    rearFlares_ = lamps;
    for (Place& lamp : rearFlares_)
        if (lamp.size <= 0.0)
            lamp.size = rearFlareSize_;
}

Headlamps::Headlamps(const Model& model, const CarLamps& lamps, const std::string& classId, double middle,
                     const BodySeat& seat, const LampPlan* plan) {
    Usual usual = usualOf(classId);
    if (plan) {
        usual.halfWidth = plan->halfWidth;
        usual.height = plan->height;
        usual.frontAt = plan->frontAt;
        usual.flare = plan->flare;
        usual.rearFlare = plan->rearFlare;
    }
    any_ = usual.front;
    colour_ = linearOf(usual.colour);
    intensity_ = usual.intensity;
    range_ = usual.range;
    angle_ = usual.angle;
    softness_ = usual.softness;
    aimSpread_ = usual.aimSpread;
    flareSize_ = usual.flare;
    rearFlareSize_ = usual.rearFlare;
    rearColour_ = linearOf(kTailRed);
    const double rearHeight = usual.rearHeight;
    // A little before the lamps, as these are only about where they are
    placeFront({{{usual.halfWidth, usual.height, usual.frontAt}},
                {{-usual.halfWidth, usual.height, usual.frontAt}}});
    for (Place& flare : frontFlares_)
        flare.at.z += 0.04;
    if (usual.rearHalfWidth > 0.01)
        placeRear({{{usual.rearHalfWidth, rearHeight, usual.rearAt}},
                   {{-usual.rearHalfWidth, rearHeight, usual.rearAt}}});
    else
        placeRear({{{0.0, rearHeight, usual.rearAt}}});
    if (plan && !plan->rear.empty()) {
        std::vector<Place> rear;
        for (const auto& [x, y, z, size] : plan->rear) {
            rear.push_back({{x, y, z}, size});
            if (x > 0.01)
                rear.push_back({{-x, y, z}, size});
        }
        placeRear(rear);
    }

    const ThreeTree tree = threeTree(model, "");
    const Json notes = carNotes(model, tree);
    const Json effects = effectsIn(notes);
    const auto axle = [&](const char* wheel) {
        const std::optional<Colour> centre =
            notes.contains("wheelCentres") ? threeIn(notes["wheelCentres"], wheel) : std::nullopt;
        return centre ? std::optional((*centre)[2]) : std::nullopt;
    };
    const Matrix bodyPlace = seat.place();
    const Vector3 toChassis{
        0.0, 0.0, middle - 0.5 * (axle("WHEEL_LF").value_or(1.5) + axle("WHEEL_LR").value_or(-1.5))};

    // Those the mod places itself
    std::vector<Place> frontLights;
    std::vector<Place> rearLights;
    std::optional<Json> frontLight;
    std::optional<Json> rearLight;
    for (const Json& entry : entriesIn(effects, "lights")) {
        const std::string kind = textIn(entry, "kind");
        const std::optional<Colour> position = threeIn(entry, "position");
        if ((kind != "headlight" && kind != "brake") || !position || !threeIn(entry, "color"))
            continue;
        const bool front = kind == "headlight";
        const auto [x, y, z] = *position;
        const Vector3 at = transformed({x, y, z}, bodyPlace) + toChassis;
        // The converter puts a lamp whose part it doesn't find in the middle of the car
        if (front ? at.z <= kEnds : at.z >= -kEnds)
            continue;
        const double given = numberIn(entry, "flareSizeM").value_or(0.0);
        const double size = given > 0.0 ? given : front ? usual.flare : usual.rearFlare;
        std::vector<Place>& to = front ? frontLights : rearLights;
        std::optional<Json>& first = front ? frontLight : rearLight;
        if (!first)
            first = entry;
        if (jsTruthy(entry, "mirrorX") && std::abs(x) > 1e-3) {
            to.push_back({{std::abs(x), at.y, at.z}, size});
            to.push_back({{-std::abs(x), at.y, at.z}, size});
        } else {
            to.push_back({at, size});
        }
    }
    bool measured = plan != nullptr;
    if (any_ && frontLight) {
        placeFront(frontLights);
        colour_ = hueOf(*frontLight).value_or(colour_);
        if (const double range = numberIn(*frontLight, "rangeM").value_or(0.0); range > 0.0)
            range_ = std::clamp(range, 40.0, 500.0);
        if (const double degrees = numberIn(*frontLight, "spotDeg").value_or(0.0); degrees > 5.0)
            angle_ = std::clamp(degrees * 0.5 * std::numbers::pi / 180.0, 0.2, std::numbers::pi * 0.45);
        if (const std::optional<double> sharp = numberIn(*frontLight, "spotSharpness"))
            softness_ = std::clamp(1.0 - *sharp, 0.3, 0.85);
        measured = true;
    }
    double tailHeight = rearHeight;
    const auto takeRear = [&](const std::vector<Place>& places, const std::optional<Colour>& colour) {
        placeRear(places);
        double sum = 0.0;
        for (const Place& place : places)
            sum += place.at.y;
        tailHeight = sum / static_cast<double>(places.size());
        rearColour_ = colour.value_or(rearColour_);
        measured = true;
    };
    if (rearLight)
        takeRear(rearLights, hueOf(*rearLight));

    // Else by the parts it lights
    struct Listed {
        std::vector<std::string> nodes;
        std::vector<std::string> materials;
    };
    std::vector<Listed> frontParts;
    std::vector<Listed> rearParts;
    std::optional<Colour> frontColour;
    std::optional<Colour> rearColour;
    bool brakes = false;
    for (const Json& entry : entriesIn(effects, "emissives")) {
        if (!threeIn(entry, "color"))
            continue;
        const std::string role = textIn(entry, "role");
        using Source = CarSignal::Source;
        const Source source = CarSignal::in(entry).source;
        const auto lower = [](std::vector<std::string> names) {
            std::ranges::transform(names, names.begin(), lowerCase);
            return names;
        };
        const Listed listed{lower(textsIn(entry, "nodes")), lower(textsIn(entry, "materials"))};
        if (role == "front" && any_ && !frontLight &&
            (source == Source::Headlights || source == Source::HighBeam)) {
            frontParts.push_back(listed);
            if (!frontColour)
                frontColour = hueOf(entry);
        } else if ((role == "rear" || role == "brake") && !rearLight &&
                   (source == Source::Headlights || source == Source::Brake)) {
            rearParts.push_back(listed);
            // The brake lamps' colour before the others'
            if (!rearColour || (role == "brake" && !brakes))
                rearColour = hueOf(entry);
            brakes = brakes || role == "brake";
        }
    }

    std::optional<Colour> eye;
    if (notes.contains("cameras") && notes["cameras"].is_object() && notes["cameras"].contains("cockpit"))
        eye = threeIn(notes["cameras"]["cockpit"], "pos");
    std::vector<Place> foundFront;
    std::vector<Place> foundRear;
    std::vector<LampBox> lampBoxes;
    struct Pane {
        std::size_t material;
        LampBox box;
        std::string name;
    };
    std::vector<Pane> panes;
    double nose = -std::numeric_limits<double>::infinity();
    double tail = std::numeric_limits<double>::infinity();
    const double frontHeight = height_;

    for (const auto& [object, top] : partsOnBody(tree)) {
        const ThreeObject& mesh = tree.objects[object];
        if (!mesh.mesh || onSteeringWheel(tree, object))
            continue;
        LampBox box = boxOf(model, mesh);
        if (box.empty())
            continue;
        box.low = transformed(box.low, bodyPlace) + toChassis;
        box.high = transformed(box.high, bodyPlace) + toChassis;
        const auto across = [&](double height) {
            return box.high.y >= height - 0.16 && box.low.y <= height + 0.16;
        };
        if (box.high.z - box.low.z < 8.0) {
            if (across(frontHeight))
                nose = std::max(nose, box.high.z);
            if (across(tailHeight))
                tail = std::min(tail, box.low.z);
        }
        const bool atFront = box.low.z > kEnds;
        const bool atBack = box.high.z < -kEnds;
        const Material material = materialOf(model, mesh);
        const std::string look = lowerCase(material.name);

        const auto isListed = [&](const std::vector<Listed>& all) {
            return std::ranges::any_of(all, [&](const Listed& one) {
                for (std::optional<std::size_t> at = object; at; at = tree.objects[*at].parent)
                    if (std::ranges::find(one.nodes, lowerCase(tree.objects[*at].name)) != one.nodes.end() &&
                        !tree.objects[*at].name.empty())
                        return true;
                return !look.empty() && std::ranges::find(one.materials, look) != one.materials.end();
            });
        };
        const auto place = [&](std::vector<Place>& to, double z) {
            const double y = (box.low.y + box.high.y) * 0.5;
            // One part for both sides
            if (box.low.x < -0.15 && box.high.x > 0.15 && box.high.x - box.low.x > 0.45) {
                const double x = std::max(std::abs(box.low.x), std::abs(box.high.x)) * 0.85;
                to.push_back({{x, y, z}});
                to.push_back({{-x, y, z}});
            } else {
                to.push_back({{(box.low.x + box.high.x) * 0.5, y, z}});
            }
        };
        if (atFront && isListed(frontParts) && !(eye && inCabin(model, tree, object, *eye)))
            place(foundFront, box.high.z);
        if (atBack && isListed(rearParts))
            place(foundRear, box.low.z);

        const std::size_t node = *mesh.node;
        if (material.unlit || lamps.lights(node, mesh.part) || onSteeringWheel(model, node))
            continue;
        const bool front = (!atBack && (isHeadlamp(material.name) || isHeadlamp(mesh.name))) ||
                           (atFront && !isNoHeadlamp(material.name) && !isNoHeadlamp(mesh.name) &&
                            (isSomeLamp(material.name) || isSomeLamp(mesh.name)));
        const bool rear = !front && atBack && !isNoTailLamp(material.name) && !isNoTailLamp(mesh.name) &&
                          (isTailLamp(material.name) || isTailLamp(mesh.name) || isSomeLamp(material.name) ||
                           isSomeLamp(mesh.name));
        if (front)
            glass_.push_back({node, mesh.part, material.emissiveTexture.has_value()});
        if (front || rear)
            lampBoxes.push_back(box);
        else if (const auto& index = model.meshes[*mesh.mesh].parts[mesh.part].material;
                 index && material.alphaMode == AlphaMode::Blend && material.baseColor[3] > kClearCover)
            panes.push_back({*index, box, mesh.name + " " + material.name});
    }

    for (const Pane& pane : panes) {
        const std::array<double, 4>& tint = model.materials[pane.material].baseColor;
        if (std::ranges::none_of(lampBoxes, [&](const LampBox& lamp) { return touches(lamp, pane.box); }) ||
            isWindow(pane.name) || (pane.box.high.z - pane.box.low.z > 1.2 && !isCover(pane.name)) ||
            std::max({tint[0], tint[1], tint[2]}) > 0.25)
            continue;
        covers_.push_back(pane.material);
    }

    if (!foundFront.empty()) {
        placeFront(foundFront);
        colour_ = frontColour.value_or(colour_);
        measured = true;
    }
    if (!foundRear.empty())
        takeRear(foundRear, rearColour);
    // Only the class's places: the glare no farther back than the body
    if (!measured) {
        if (nose > 1.2 && nose < 4.0)
            for (Place& flare : frontFlares_)
                flare.at.z = std::max(usual.frontAt, nose - 0.04) + 0.06;
        if (tail < -1.2 && tail > -4.0)
            for (Place& flare : rearFlares_)
                flare.at.z = std::min(usual.rearAt, tail + 0.04) - 0.06;
    }
    // From here on as the car's model has them
    front_ -= toChassis.z;
    for (Vector3& lamp : twins_)
        lamp.z -= toChassis.z;
    for (std::vector<Place>* flares : {&frontFlares_, &rearFlares_})
        for (Place& flare : *flares)
            flare.at.z -= toChassis.z;
}

void Headlamps::lightParts(Model& model, std::span<const LampIsland> islands) {
    if (islands.empty())
        return;
    // Those of one material together, as they share its picture
    std::map<std::size_t, std::vector<Glass*>> byMaterial;
    for (Glass& glass : glass_) {
        const std::optional<std::size_t>& mesh = model.nodes[glass.node].mesh;
        if (mesh && model.meshes[*mesh].parts[glass.part].material)
            byMaterial[*model.meshes[*mesh].parts[glass.part].material].push_back(&glass);
    }
    for (const auto& [index, all] : byMaterial) {
        std::vector<std::array<float, 2>> places;
        for (const Glass* glass : all) {
            const MeshPart& part = model.meshes[*model.nodes[glass->node].mesh].parts[glass->part];
            for (const std::uint32_t corner : part.indices)
                places.push_back(part.vertices[corner].uv);
        }
        // The tail lamps may have the same one
        Material lit = model.materials[index];
        const std::optional<std::size_t> own = lit.baseColorTexture;
        const int size = own ? std::clamp(model.images[model.textures[*own].image].width, 64, 1024) : 512;
        std::optional<Image> mask = islandMask(places, islands, size);
        if (!mask)
            continue;
        Texture texture = own ? model.textures[*own] : Texture{};
        texture.image = model.images.size();
        model.images.push_back(std::move(*mask));
        lit.emissiveTexture = model.textures.size();
        lit.emissive = {};
        model.textures.push_back(texture);
        for (Glass* glass : all) {
            model.meshes[*model.nodes[glass->node].mesh].parts[glass->part].material = model.materials.size();
            glass->parts = true;
            glass->pictured = false;
        }
        model.materials.push_back(std::move(lit));
    }
}

Vector3 Headlamps::lifted(const Vector3& lamp) {
    return lamp + Vector3{0.0, kBeamLift, 0.0};
}

Vector3 Headlamps::aimOf(const Vector3& lamp, double toSide, bool high) {
    return {lamp.x + toSide * (high ? 0.6 : 1.0), high ? lamp.y + kHighAimRise : kLowAimHeight,
            lamp.z + (high ? kHighAim : kLowAim)};
}

std::vector<LampSpot> Headlamps::spots(Beam beam, const Matrix& axes, bool twin) const {
    if (beam == Beam::Dark)
        return {};
    const bool high = beam == Beam::High;
    const auto spot = [&](const Vector3& lamp, double toSide, double angle, double gain) {
        const Vector3 from = transformed(lifted(lamp), axes);
        const Vector3 aim = transformed(aimOf(lamp, toSide, high), axes);
        const double strength = intensity_ * kBeamGain * gain * (high ? kHighGain : 1.0);
        const Vector3 way = aim - from;
        return LampSpot{from,
                        way * (1.0 / std::sqrt(dot(way, way))),
                        {colour_[0] * strength, colour_[1] * strength, colour_[2] * strength},
                        range_ * (high ? kHighReach : 1.0),
                        std::cos(angle),
                        std::cos(angle * (1.0 - std::max(softness_, kLeastSoftness)))};
    };
    if (twin)
        return {spot(twins_[0], aimSpread_, angle_ * kBeamAngle, 1.0),
                spot(twins_[1], -aimSpread_, angle_ * kBeamAngle, 1.0)};
    return {spot({0.0, height_, front_}, 0.0,
                 std::min(std::numbers::pi * 0.46, angle_ * kMergedAngle * kBeamAngle), kMergedGain)};
}

std::vector<LampFlare> Headlamps::flares(Beam beam, bool on, bool braking, const Matrix& axes,
                                         const Vector3& eye, bool fromCar) const {
    std::vector<LampFlare> out;
    const Vector3 forwards = column(axes, 2);
    // Each shows by itself, but all as strongly as the one that shows most
    const auto add = [&](const std::vector<Place>& lamps, double way, double from, double whole,
                         double larger, const Colour& colour, double strength) {
        const std::size_t first = out.size();
        double most = 0.0;
        for (const Place& lamp : lamps) {
            const Vector3 at = transformed(lamp.at, axes);
            const Vector3 toEye = eye - at;
            const double distance = std::sqrt(dot(toEye, toEye));
            const double along = way * dot(toEye, forwards);
            const double shows = along > 0.1 ? smoothStep(along / distance, from, whole) : 0.0;
            most = std::max(most, shows);
            if (shows > 0.01)
                out.push_back({at, lamp.size * larger, {}});
        }
        for (std::size_t i = first; i < out.size(); i++)
            for (std::size_t c = 0; c < 3; c++)
                out[i].light[c] = colour[c] * strength * most;
    };
    if (beam != Beam::Dark && !fromCar) {
        const bool high = beam == Beam::High;
        add(frontFlares_, 1.0, 0.12, 0.55, high ? kHighFlare : 1.0, colour_, high ? kHighFlareGain : 0.9);
    }
    if (on || braking)
        add(rearFlares_, -1.0, 0.05, 0.45, braking ? 1.32 : 1.0, rearColour_, braking ? 0.92 : 0.36);
    return out;
}

std::vector<RoadLamp> Headlamps::roadLamps(bool on, bool braking, const Matrix& axes) const {
    std::vector<RoadLamp> out;
    if (!on && !braking)
        return out;
    // The right, the middle and the left
    std::array<std::vector<const Place*>, 3> groups;
    for (const Place& lamp : rearFlares_)
        groups[lamp.at.x > kMiddle ? 2 : lamp.at.x < -kMiddle ? 0 : 1].push_back(&lamp);
    for (const std::vector<const Place*>& group : groups) {
        if (group.empty())
            continue;
        const auto count = static_cast<double>(group.size());
        Vector3 sum;
        double size = 0.0;
        for (const Place* lamp : group) {
            sum = sum + transformed(lamp->at, axes);
            size = std::max(size, lamp->size);
        }
        const double strength = (braking ? kBrakeInRoad : kTailInRoad) * std::min(2.0, count);
        out.push_back(
            {.at = sum * (1.0 / count),
             .light = {kRedInRoad[0] * strength, kRedInRoad[1] * strength, kRedInRoad[2] * strength},
             .radius = size * 0.5});
    }
    return out;
}

std::optional<RoadBeam> Headlamps::roadBeam(Beam beam, const Matrix& axes) const {
    if (beam == Beam::Dark)
        return std::nullopt;
    const bool high = beam == Beam::High;
    const Vector3 lamp{0.0, height_, front_};
    const Vector3 from = transformed(lifted(lamp), axes);
    return RoadBeam{from, normalized(transformed(aimOf(lamp, 0.0, high), axes) - from),
                    intensity_ * kMergedGain * (high ? kHighGain : 1.0), range_ * (high ? kHighReach : 1.0)};
}

std::vector<PartGlow> Headlamps::glass(Beam beam, bool lit) const {
    std::vector<PartGlow> out;
    if (beam == Beam::Dark && !(lit && any_))
        return out;
    for (const Glass& glass : glass_) {
        const double strength = beam == Beam::High  ? kGlassHigh
                                : glass.parts       ? kGlassParts
                                : glass.pictured    ? kGlassPictured
                                : beam == Beam::Low ? kGlassLow
                                                    : kGlassLit;
        const Colour colour = glass.pictured ? Colour{1.0, 1.0, 1.0} : colour_;
        out.push_back(
            {glass.node, glass.part, {colour[0] * strength, colour[1] * strength, colour[2] * strength}});
    }
    return out;
}

} // namespace lcd
