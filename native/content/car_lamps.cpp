#include "content/car_lamps.hpp"

#include "content/extfx_values.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <regex>
#include <string>
#include <utility>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// The brightest a lamp gets, or the picture's highlights would swallow it
constexpr double kBrightest = 16.0;
/// The same for one in the cabin, by day
constexpr double kBrightestInCabin = 1.6;

struct Box {
    Vector3 low{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
                std::numeric_limits<double>::infinity()};
    Vector3 high{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
                 -std::numeric_limits<double>::infinity()};

    void add(const Vector3& p) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    bool empty() const { return !(low.x <= high.x); }
    Vector3 middle() const { return {(low.x + high.x) * 0.5, (low.y + high.y) * 0.5, (low.z + high.z) * 0.5}; }
};

/// The box in the car's space around the box in the part's own: Three.js's Box3.applyMatrix4
Box boxOf(const Model& model, const ThreeObject& mesh) {
    Box own;
    for (const Vertex& v : model.meshes[*mesh.mesh].parts[mesh.part].vertices)
        own.add({v.position[0], v.position[1], v.position[2]});
    Box out;
    if (own.empty())
        return out;
    for (std::size_t corner = 0; corner < 8; corner++)
        out.add(transformed({(corner & 4) != 0 ? own.high.x : own.low.x, (corner & 2) != 0 ? own.high.y : own.low.y,
                             (corner & 1) != 0 ? own.high.z : own.low.z},
                            mesh.world));
    return out;
}

/// Around the driver's eye, as far as the dash, the seat, the switches and the roof
bool inCabin(const Model& model, const ThreeTree& tree, std::size_t object, const std::array<double, 3>& eye) {
    // With all that hangs from it
    Box box;
    tree.traverse(object, [&](std::size_t o) {
        if (!tree.objects[o].mesh)
            return;
        const Box one = boxOf(model, tree.objects[o]);
        if (!one.empty()) {
            box.add(one.low);
            box.add(one.high);
        }
    });
    const Vector3 at = box.empty() ? Vector3{} : box.middle();
    return std::abs(at.x) <= 0.8 && at.y >= eye[1] - 0.9 && at.y <= eye[1] + 0.45 && at.z >= eye[2] - 0.7 &&
           at.z <= eye[2] + 1.2;
}

bool matches(const std::string& name, const std::regex& what) {
    return std::regex_search(name, what);
}

// What cars' files call the lamps at the tail, and what sounds like one but isn't
bool isTailLamp(const std::string& name) {
    static const std::regex kNames("tail_?light|rear_?light|brake_?light|stop_?light|lamp_?rear",
                                   std::regex::icase | std::regex::optimize);
    return matches(name, kNames);
}
bool isSomeLamp(const std::string& name) {
    static const std::regex kNames("(?:^|_)lights?(?:_?\\d+)?$|interactive_lights",
                                   std::regex::icase | std::regex::optimize);
    return matches(name, kNames);
}
bool isNoTailLamp(const std::string& name) {
    static const std::regex kNames("head_?light|front_?light|reverse|indicator|amber|dash|wheel|steer|interior|clearled|"
                                   "glass|caliper|disc|drum|reflector",
                                   std::regex::icase | std::regex::optimize);
    return matches(name, kNames);
}

/// A mirror's glass, which a mod lights to show a camera's picture: there the mirror itself is drawn
bool isMirrorGlass(const ThreeTree& tree, std::size_t object, const std::vector<std::string>& keys,
                   const std::string& material) {
    const std::optional<std::size_t> parent = tree.objects[object].parent;
    if (jsTruthy(tree.objects[object].userData, "mirror") ||
        (parent && jsTruthy(tree.objects[*parent].userData, "mirror")))
        return true;
    // A lamp in a mirror's housing is one, glass or not
    static const std::regex kLamp("turn|indic|blink|signal|light|led", std::regex::optimize);
    if (std::ranges::any_of(keys, [](const std::string& key) { return matches(key, kLamp); }))
        return false;
    const auto any = [&](const char* word) {
        return std::ranges::any_of(keys, [&](const std::string& key) { return key.find(word) != std::string::npos; });
    };
    return any("mirror") && (material.find("glass") != std::string::npos || any("glass"));
}

/// A part of a mesh that could be a lamp
struct Slot {
    std::size_t object;
    std::vector<std::string> keys;
    std::string material;
};

/// Those of one of the nodes and of one of the materials; without any such, those of either
std::vector<std::size_t> slotsOf(const std::vector<Slot>& slots, const std::vector<std::string>& nodes,
                                 const std::vector<std::string>& materials) {
    std::vector<std::string> nodeKeys;
    for (const std::string& name : nodes)
        for (std::string& key : nameKeys(trimmed(name)))
            nodeKeys.push_back(std::move(key));
    std::vector<std::string> materialKeys;
    for (const std::string& name : materials)
        if (std::string key = lowerCase(trimmed(name)); !key.empty())
            materialKeys.push_back(std::move(key));
    std::vector<std::size_t> both;
    std::vector<std::size_t> either;
    for (std::size_t i = 0; i < slots.size(); i++) {
        const bool byNode = std::ranges::any_of(
            nodeKeys, [&](const std::string& key) { return std::ranges::find(slots[i].keys, key) != slots[i].keys.end(); });
        const bool byMaterial = std::ranges::find(materialKeys, slots[i].material) != materialKeys.end();
        if (byNode && byMaterial)
            both.push_back(i);
        if (byNode || byMaterial)
            either.push_back(i);
    }
    return both.empty() ? either : both;
}

double smoothStep(double x, double from, double to) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

/// 0 with the sun 6 degrees down, 1 from 15 up
double daylightShare(double sunElevationDeg) {
    return smoothStep(sunElevationDeg, -6.0, 15.0);
}

} // namespace

double cabinBacklight(double sunElevationDeg) {
    if (!std::isfinite(sunElevationDeg))
        return 1.0;
    constexpr double kNight = 0.4;
    return kNight + (1.0 - kNight) * daylightShare(sunElevationDeg);
}

CarLamps::CarLamps(const Model& model, double middle) {
    const ThreeTree tree = threeTree(model, "");
    const Json notes = carNotes(model, tree);
    const Json effects = effectsIn(notes);

    // Not parts without light (Three.js's MeshBasicMaterial)
    std::vector<Slot> slots;
    const auto materialOf = [&](std::size_t object) -> Material {
        const ThreeObject& mesh = tree.objects[object];
        const auto& m = model.meshes[*mesh.mesh].parts[mesh.part].material;
        return m ? model.materials[*m] : Material{};
    };
    for (const auto& [object, top] : partsOnBody(tree)) {
        if (!tree.objects[object].mesh)
            continue;
        const Material material = materialOf(object);
        if (!material.unlit)
            slots.push_back({object, keysUpTo(tree, object, top), lowerCase(material.name)});
    }

    // The lamps the mod lists, by the parts they light
    std::vector<Json> entries = entriesIn(effects, "emissives");
    std::erase_if(entries, [](const Json& entry) { return !threeIn(entry, "color"); });
    std::vector<std::vector<std::size_t>> lit;
    std::vector<std::vector<std::size_t>> channelsOf(slots.size());
    // Those the headlights shine through
    std::vector<bool> lens(slots.size(), false);
    for (std::size_t i = 0; i < entries.size(); i++) {
        lit.push_back(slotsOf(slots, textsIn(entries[i], "nodes"), textsIn(entries[i], "materials")));
        for (const std::size_t s : lit.back())
            channelsOf[s].push_back(i);
    }
    // What the headlights shine through and what they light are theirs: dark by day, whatever the material says
    std::size_t next = entries.size();
    for (const Json& entry : entriesIn(effects, "refractingHeadlights")) {
        for (const std::size_t s : slotsOf(slots, textsIn(entry, "surfaceNodes"), textsIn(entry, "surfaceMaterials"))) {
            channelsOf[s].push_back(next);
            lens[s] = true;
        }
        for (const std::size_t s : slotsOf(slots, textsIn(entry, "insideNodes"), textsIn(entry, "insideMaterials")))
            channelsOf[s].push_back(next + 1);
        next += 2;
    }

    std::optional<std::array<double, 3>> eye;
    if (notes.contains("cameras") && notes["cameras"].is_object() && notes["cameras"].contains("cockpit"))
        eye = threeIn(notes["cameras"]["cockpit"], "pos");
    std::vector<std::optional<std::size_t>> glassOf(slots.size());
    for (std::size_t s = 0; s < slots.size(); s++) {
        const std::size_t object = slots[s].object;
        if (channelsOf[s].empty() || isMirrorGlass(tree, object, slots[s].keys, slots[s].material))
            continue;
        const Material material = materialOf(object);
        Glass glass;
        glass.channels = channelsOf[s];
        glass.cabin = eye && !lens[s] && inCabin(model, tree, object, *eye);
        // A dash shows its markings, not its whole face
        glass.throughColour = glass.cabin && !material.emissiveTexture && material.baseColorTexture &&
                              material.emissive == std::array{0.0, 0.0, 0.0};
        auto same = std::ranges::find_if(glasses_, [&](const Glass& g) {
            return g.channels == glass.channels && g.cabin == glass.cabin && g.throughColour == glass.throughColour;
        });
        if (same == glasses_.end())
            same = glasses_.insert(glasses_.end(), std::move(glass));
        same->places.push_back({*tree.objects[object].node, tree.objects[object].part});
        glassOf[s] = static_cast<std::size_t>(same - glasses_.begin());
    }

    const std::optional<Json> dimming =
        effects.contains("adaptiveEmissive") && effects["adaptiveEmissive"].is_object()
            ? std::optional(effects["adaptiveEmissive"])
            : std::nullopt;
    if (dimming) {
        dimming_ = std::clamp(numberIn(*dimming, "intensity").value_or(1.0), 0.0, 1.0);
        headlightDimming_ = std::clamp(numberIn(*dimming, "headlightsDimming").value_or(0.35), 0.0, 0.8);
    }
    for (std::size_t i = 0; i < entries.size(); i++) {
        const Json& entry = entries[i];
        const std::array<double, 3> colour = *threeIn(entry, "color");
        Channel channel;
        for (const std::size_t s : lit[i])
            if (glassOf[s] && std::ranges::find(channel.glasses, *glassOf[s]) == channel.glasses.end())
                channel.glasses.push_back(*glassOf[s]);
        if (channel.glasses.empty())
            continue;
        channel.signal = CarSignal::in(entry);
        const double strength = numberIn(entry, "intensity").value_or(1.0);
        const std::array<double, 3> off = threeIn(entry, "offColor").value_or(std::array{0.0, 0.0, 0.0});
        for (std::size_t c = 0; c < 3; c++) {
            channel.on[c] = std::max(0.0, colour[c]) * strength;
            channel.off[c] = std::max(0.0, off[c]);
        }
        channel.lagUpS = numberIn(entry, "lagUpS").value_or(0.0);
        channel.lagDownS = numberIn(entry, "lagDownS").value_or(0.0);
        channel.blinkHz = numberIn(entry, "blinkHz").value_or(0.0);
        channel.blinkDuty = numberIn(entry, "blinkDuty").value_or(0.5);
        channel.blinkOffsetS = numberIn(entry, "blinkOffsetS").value_or(0.0);
        // The cabin's are dimmed by its backlight already
        const std::string source = textIn(entry, "source");
        const bool said = entry.contains("adaptive") && entry["adaptive"].is_boolean();
        const bool wanted = said ? entry["adaptive"].get<bool>()
                                 : dimming && (textIn(entry, "role") == "interior" || source == "dash" || source == "interior");
        channel.adaptive =
            wanted && !std::ranges::all_of(channel.glasses, [&](std::size_t g) { return glasses_[g].cabin; });
        channels_.push_back(std::move(channel));
    }

    // Lamps by their names. Where the tail begins is measured from the centre of gravity.
    const auto axle = [&](const char* wheel) {
        const std::optional<std::array<double, 3>> centre =
            notes.contains("wheelCentres") ? threeIn(notes["wheelCentres"], wheel) : std::nullopt;
        return centre ? std::optional((*centre)[2]) : std::nullopt;
    };
    const double forwards = middle - 0.5 * (axle("WHEEL_LF").value_or(1.5) + axle("WHEEL_LR").value_or(-1.5));
    for (std::size_t s = 0; s < slots.size(); s++) {
        const std::size_t object = slots[s].object;
        bool wheel = false;
        for (std::optional<std::size_t> at = object; at; at = tree.objects[*at].parent)
            wheel = wheel || tree.objects[*at].name == "STEER" || tree.objects[*at].name == "STEER_BASE";
        if (glassOf[s] || wheel)
            continue;
        const Box box = boxOf(model, tree.objects[object]);
        if (box.empty() || !(box.high.z + forwards < -0.5))
            continue;
        const Material material = materialOf(object);
        const std::string& name = tree.objects[object].name;
        if (isNoTailLamp(material.name) || isNoTailLamp(name))
            continue;
        if (isTailLamp(material.name) || isTailLamp(name) || isSomeLamp(material.name) || isSomeLamp(name))
            tailLamps_.push_back(
                {{*tree.objects[object].node, tree.objects[object].part}, material.emissiveTexture.has_value()});
    }
}

std::vector<PartGlow> CarLamps::glow(Memory& memory, const CarReadings& car, const CarSurroundings& around,
                                     double seconds) const {
    // As the web takes a frame's time: one without any counts as a 60th, a long one as a quarter of a second
    const double step = std::isfinite(seconds) && seconds > 0.0 ? std::min(seconds, 0.25) : 1.0 / 60.0;
    memory.seconds += step;
    memory.levels.resize(channels_.size(), 0.0);

    const double night = 1.0 - (1.0 - daylightShare(around.sunElevationDeg)) * 0.45 * dimming_;
    const double byHeadlights = around.headlights ? 1.0 - headlightDimming_ * dimming_ : 1.0;
    const double dimmed = std::clamp(night * byHeadlights, 0.18, 1.0);

    std::vector<std::array<double, 3>> light(glasses_.size());
    for (std::size_t i = 0; i < channels_.size(); i++) {
        const Channel& channel = channels_[i];
        double& now = memory.levels[i];
        now = lagged(now, channel.signal.level(car, around), step, channel.lagUpS, channel.lagDownS);
        const double level =
            now * (blinksOn(memory.seconds, channel.blinkHz, channel.blinkDuty, channel.blinkOffsetS) ? 1.0 : 0.0);
        const double scale = channel.adaptive ? dimmed : 1.0;
        for (const std::size_t g : channel.glasses)
            for (std::size_t c = 0; c < 3; c++)
                light[g][c] += std::max(0.0, (channel.off[c] + (channel.on[c] - channel.off[c]) * level) * scale);
    }

    std::vector<PartGlow> out;
    const double backlight = cabinBacklight(around.sunElevationDeg);
    for (std::size_t g = 0; g < glasses_.size(); g++) {
        const Glass& glass = glasses_[g];
        const double peak = std::max({light[g][0], light[g][1], light[g][2]});
        const double strength =
            glass.cabin ? std::min(peak, kBrightestInCabin) * backlight : std::min(peak, kBrightest);
        std::array<double, 3> shown{};
        if (peak > 1e-5)
            for (std::size_t c = 0; c < 3; c++)
                shown[c] = light[g][c] * (1.0 / peak) * strength;
        for (const Place& place : glass.places)
            out.push_back({place.node, place.part, shown,
                           glass.throughColour ? PartGlow::Through::Colour : PartGlow::Through::Emissive});
    }

    // By name: any touch of the pedal lights them
    const bool braking = car.brake > 0.05;
    if (braking || around.headlights)
        for (const TailLamp& lamp : tailLamps_) {
            // The colour of a red lamp (0xff1e12), linear; and how brightly, when it brakes and else
            constexpr std::array kRed{1.0, 0.012983032338510335, 0.006048833020386069};
            const double strength = lamp.pictured ? (braking ? 4.2 : 1.1) : braking ? 3.6 : 1.0;
            const std::array<double, 3> colour = lamp.pictured ? std::array{1.0, 1.0, 1.0} : kRed;
            out.push_back({lamp.place.node, lamp.place.part,
                           {colour[0] * strength, colour[1] * strength, colour[2] * strength}});
        }
    return out;
}

} // namespace lcd
