#include "content/car_lamps.hpp"

#include "content/extfx_values.hpp"
#include "content/lamp_parts.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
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

// What cars' files call the lamps at the tail, and what sounds like one but isn't
bool isTailLamp(const std::string& name) {
    static const std::regex kNames("tail_?light|rear_?light|brake_?light|stop_?light|lamp_?rear",
                                   std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
bool isSomeLamp(const std::string& name) {
    static const std::regex kNames("(?:^|_)lights?(?:_?\\d+)?$|interactive_lights",
                                   std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
}
bool isNoTailLamp(const std::string& name) {
    static const std::regex kNames("head_?light|front_?light|reverse|indicator|amber|dash|wheel|steer|interior|clearled|"
                                   "glass|caliper|disc|drum|reflector",
                                   std::regex::icase | std::regex::optimize);
    return hasWord(name, kNames);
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
    if (std::ranges::any_of(keys, [](const std::string& key) { return hasWord(key, kLamp); }))
        return false;
    const auto any = [&](const char* word) {
        return std::ranges::any_of(keys, [&](const std::string& key) { return key.find(word) != std::string::npos; });
    };
    return any("mirror") && (material.find("glass") != std::string::npos || any("glass"));
}

double smoothStep(double x, double from, double to) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

/// As the web takes a frame's time: one without any counts as a 60th, a long one as a quarter of a second
double frameTime(double seconds) {
    return std::isfinite(seconds) && seconds > 0.0 ? std::min(seconds, 0.25) : 1.0 / 60.0;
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

std::optional<CarLamps::Glare> CarLamps::glareOf(const Json& entry,
                                                 const std::optional<std::array<double, 3>>& eye) {
    static const std::regex kInCabin("interior|cabin|cockpit", std::regex::icase | std::regex::optimize);
    // As wide as the kind's (m)
    static const std::map<std::string, double> kSizes{
        {"cornering_left", 0.22}, {"cornering_right", 0.22}, {"brakedisc", 0.18},
        {"extra", 0.18},          {"reverse", 0.16},         {"turn_left", 0.15},
        {"turn_right", 0.15},     {"flame", 0.24},           {"license_plate", 0.1}};
    const std::string kind = textIn(entry, "kind");
    const auto usual = kSizes.find(kind);
    const std::optional<std::array<double, 3>> position = threeIn(entry, "position");
    const std::optional<std::array<double, 3>> colour = threeIn(entry, "color");
    if (usual == kSizes.end() || !position || !colour || hasWord(textIn(entry, "id"), kInCabin))
        return std::nullopt;
    const Vector3 at{(*position)[0], (*position)[1], (*position)[2]};
    // The converter puts a lamp whose part it doesn't find in the middle of the car
    if ((std::abs(at.x) < 0.02 && std::abs(at.z) < 0.02) || (eye && inCabin(at, *eye)))
        return std::nullopt;
    Glare out;
    // Some mods' are metres wide
    out.size = std::clamp(numberIn(entry, "flareSizeM").value_or(usual->second), 0.0, 0.5);
    if (out.size <= 1e-3)
        return std::nullopt;
    out.places.push_back(at);
    if (jsTruthy(entry, "mirrorX") && std::abs(at.x) > 1e-3)
        out.places.push_back({-at.x, at.y, at.z});
    const double peak = std::max({(*colour)[0], (*colour)[1], (*colour)[2]});
    for (std::size_t c = 0; c < 3; c++)
        out.colour[c] = peak <= 1e-5 ? 1.0 : std::max(0.0, (*colour)[c]) * (peak > 2.5 ? 2.5 / peak : 1.0);
    const bool corner = kind.starts_with("cornering");
    if (corner)
        out.corner = kind == "cornering_left" ? Glare::Side::Left : Glare::Side::Right;
    out.signal = CarSignal::in(entry);
    out.lagUpS = numberIn(entry, "lagUpS").value_or(corner ? 0.12 : 0.0);
    out.lagDownS = numberIn(entry, "lagDownS").value_or(corner ? 0.25 : 0.0);
    out.blinkHz = numberIn(entry, "blinkHz").value_or(kind.starts_with("turn") ? 1.5 : 0.0);
    out.blinkOffsetS = numberIn(entry, "blinkOffsetS").value_or(0.0);
    return out;
}

CarLamps::CarLamps(const Model& model, double middle) {
    const ThreeTree tree = threeTree(model, "");
    const Json notes = carNotes(model, tree);
    const Json effects = effectsIn(notes);

    const std::vector<LampSlot> slots = lampSlots(model, tree);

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
    const std::vector<Json> panels = [&] {
        std::vector<Json> out = entriesIn(effects, "ledPanels");
        std::erase_if(out, [](const Json& panel) { return !threeIn(panel, "color"); });
        return out;
    }();
    std::vector<std::vector<std::size_t>> panelLit;
    for (const Json& panel : panels) {
        panelLit.push_back(slotsOf(slots, textsIn(panel, "nodes"), textsIn(panel, "materials")));
        for (const std::size_t s : panelLit.back())
            channelsOf[s].push_back(next);
        next++;
    }
    struct Behind {
        std::vector<std::size_t> before;
        std::vector<std::size_t> inside;
    };
    std::vector<Behind> behind;
    const std::vector<Json> lenses = entriesIn(effects, "refractingHeadlights");
    for (const Json& entry : lenses) {
        behind.push_back({slotsOf(slots, textsIn(entry, "surfaceNodes"), textsIn(entry, "surfaceMaterials")),
                          slotsOf(slots, textsIn(entry, "insideNodes"), textsIn(entry, "insideMaterials"))});
        for (const std::size_t s : behind.back().before) {
            channelsOf[s].push_back(next);
            lens[s] = true;
        }
        for (const std::size_t s : behind.back().inside)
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
        const Material material = materialOf(model, tree.objects[object]);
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
    const auto glassesOf = [&](const std::vector<std::size_t>& of) {
        std::vector<std::size_t> out;
        for (const std::size_t s : of)
            if (glassOf[s] && std::ranges::find(out, *glassOf[s]) == out.end())
                out.push_back(*glassOf[s]);
        return out;
    };
    for (std::size_t i = 0; i < entries.size(); i++) {
        const Json& entry = entries[i];
        const std::array<double, 3> colour = *threeIn(entry, "color");
        Channel channel;
        channel.glasses = glassesOf(lit[i]);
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

    for (std::size_t i = 0; i < panels.size(); i++) {
        const std::string mode = textIn(panels[i], "mode");
        const std::array<double, 3> colour = *threeIn(panels[i], "color");
        const double strength = numberIn(panels[i], "intensity").value_or(2.2);
        panels_.push_back({mode == "class"   ? Panel::Mode::Class
                           : mode == "flag"  ? Panel::Mode::Flag
                           : mode == "flash" ? Panel::Mode::Flash
                                             : Panel::Mode::Number,
                           {std::max(0.0, colour[0]), std::max(0.0, colour[1]), std::max(0.0, colour[2])},
                           strength,
                           glassesOf(panelLit[i])});
    }
    for (std::size_t i = 0; i < lenses.size(); i++) {
        const std::array<double, 3> colour =
            threeIn(lenses[i], "color").value_or(std::array{1.0, 0.97, 0.92});
        lenses_.push_back({{std::max(0.0, colour[0]), std::max(0.0, colour[1]), std::max(0.0, colour[2])},
                           numberIn(lenses[i], "intensity").value_or(4.5),
                           glassesOf(behind[i].inside),
                           glassesOf(behind[i].before)});
    }
    for (const Json& entry : entriesIn(effects, "lights"))
        if (std::optional<Glare> glare = glareOf(entry, eye))
            glares_.push_back(std::move(*glare));

    // Lamps by their names. Where the tail begins is measured from the centre of gravity.
    const auto axle = [&](const char* wheel) {
        const std::optional<std::array<double, 3>> centre =
            notes.contains("wheelCentres") ? threeIn(notes["wheelCentres"], wheel) : std::nullopt;
        return centre ? std::optional((*centre)[2]) : std::nullopt;
    };
    const double forwards = middle - 0.5 * (axle("WHEEL_LF").value_or(1.5) + axle("WHEEL_LR").value_or(-1.5));
    for (std::size_t s = 0; s < slots.size(); s++) {
        const std::size_t object = slots[s].object;
        if (glassOf[s] || onSteeringWheel(tree, object))
            continue;
        const LampBox box = boxOf(model, tree.objects[object]);
        if (box.empty() || !(box.high.z + forwards < -0.5))
            continue;
        const Material material = materialOf(model, tree.objects[object]);
        const std::string& name = tree.objects[object].name;
        if (isNoTailLamp(material.name) || isNoTailLamp(name))
            continue;
        if (isTailLamp(material.name) || isTailLamp(name) || isSomeLamp(material.name) || isSomeLamp(name))
            tailLamps_.push_back(
                {{*tree.objects[object].node, tree.objects[object].part}, material.emissiveTexture.has_value()});
    }
}

bool CarLamps::lights(std::size_t node, std::size_t part) const {
    return std::ranges::any_of(glasses_, [&](const Glass& glass) {
        return std::ranges::any_of(glass.places,
                                   [&](const Place& p) { return p.node == node && p.part == part; });
    });
}

std::vector<PartGlow> CarLamps::glow(Memory& memory, const CarReadings& car, const CarSurroundings& around,
                                     double seconds) const {
    const double step = frameTime(seconds);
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

    const auto shine = [&](const std::vector<std::size_t>& glasses, const std::array<double, 3>& colour,
                           double strength) {
        for (const std::size_t g : glasses)
            for (std::size_t c = 0; c < 3; c++)
                light[g][c] += colour[c] * strength;
    };
    const auto blink = [&](double hz) { return blinksOn(memory.seconds, hz, 0.5, 0.0) ? 1.0 : 0.0; };
    for (const Panel& panel : panels_) {
        std::array<double, 3> colour = panel.colour;
        double strength = panel.strength * (0.55 + 0.45 * daylightShare(around.sunElevationDeg));
        switch (panel.mode) {
        case Panel::Mode::Class:
            break;
        case Panel::Mode::Number:
            strength *= around.pitLimiter                        ? 0.35 + 0.65 * blink(2.0)
                        : around.place > 0 && around.place <= 3 ? 1.15
                                                                : 1.0;
            break;
        case Panel::Mode::Flash:
            strength *= blink(around.highBeam ? 6.0 : 2.5) * (around.highBeam ? 1.5 : 1.0);
            break;
        case Panel::Mode::Flag:
            if (around.flag == CarSurroundings::Flag::DoubleYellow) {
                colour = {1.0, 0.85, 0.0};
                strength *= blink(4.0) * 1.4;
            } else if (around.flag == CarSurroundings::Flag::Yellow) {
                colour = {1.0, 0.82, 0.0};
                strength *= blink(2.2) * 1.25;
            } else if (around.flag == CarSurroundings::Flag::Blue) {
                colour = {0.1, 0.48, 1.0};
                strength *= blink(3.0) * 1.3;
            } else if (around.pitLimiter) {
                colour = {1.0, 0.52, 0.05};
                strength *= blink(2.0) * 1.1;
            } else {
                strength *= around.headlights ? 0.55 : 0.3;
            }
            break;
        }
        shine(panel.glasses, colour, strength);
    }
    memory.behindLenses.resize(2 * lenses_.size(), 0.0);
    for (std::size_t i = 0; i < lenses_.size(); i++) {
        const Lens& lens = lenses_[i];
        double& low = memory.behindLenses[2 * i];
        double& high = memory.behindLenses[2 * i + 1];
        low = lagged(low, around.headlights ? 1.0 : 0.0, step, 0.04, 0.08);
        high = lagged(high, around.highBeam ? 1.0 : 0.0, step, 0.03, 0.06);
        const double level = std::max(low, high * 2.2);
        shine(lens.inside, lens.colour, lens.strength * level);
        shine(lens.before, lens.colour, 0.14 * level);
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

std::vector<LampFlare> CarLamps::flares(Memory& memory, const CarReadings& car, const CarSurroundings& around,
                                        const Matrix& body, double seconds) const {
    // How far the wheel is turned before the lamp on that side comes on
    constexpr double kCornering = 0.22;
    constexpr double kStrength = 0.78;
    std::vector<LampFlare> out;
    memory.glares.resize(glares_.size(), 0.0);
    for (std::size_t i = 0; i < glares_.size(); i++) {
        const Glare& glare = glares_[i];
        const bool left = car.steering < -kCornering || around.turnLeft;
        const bool right = car.steering > kCornering || around.turnRight;
        const double wanted = glare.corner == Glare::Side::Any ? glare.signal.level(car, around)
                              : around.headlights && (glare.corner == Glare::Side::Left ? left : right) ? 1.0
                                                                                                        : 0.0;
        double& now = memory.glares[i];
        now = lagged(now, wanted, frameTime(seconds), glare.lagUpS, glare.lagDownS);
        const double level = blinksOn(memory.seconds, glare.blinkHz, 0.5, glare.blinkOffsetS) ? now : 0.0;
        if (level <= 0.01)
            continue;
        const double strength = std::clamp(kStrength * level, 0.0, 1.0);
        for (const Vector3& place : glare.places)
            out.push_back(
                {transformed(place, body),
                 glare.size,
                 {glare.colour[0] * strength, glare.colour[1] * strength, glare.colour[2] * strength}});
    }
    return out;
}

} // namespace lcd
