#include "content/car_extras.hpp"

#include "content/extfx_values.hpp"
#include "content/three_tree.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>

namespace lcd {

namespace {

using Json = nlohmann::json;
using Source = CarSignal::Source;

/// A slow frame moves the parts no farther than this one does (s)
constexpr double kLongest = 0.1;

double between0And1(double v) {
    return v <= 0.0 ? 0.0 : v >= 1.0 ? 1.0 : v;
}

double share(double value, double low, double high) {
    if (!std::isfinite(value))
        return 0.0;
    if (high <= low)
        return value >= low ? 1.0 : 0.0;
    return between0And1((value - low) / (high - low));
}

/// Every switch that anything in it reads, however deep the web looks
void findSwitches(const Json& in, int depth, std::array<bool, 8>& there) {
    constexpr int kDeepest = 6;
    if (depth > kDeepest || !in.is_structured())
        return;
    if (const CarSignal signal = CarSignal::in(in); signal.source == Source::Switch)
        there[signal.which] = true;
    for (const auto& [key, value] : in.items())
        if (key != "source")
            findSwitches(value, depth + 1, there);
}

std::optional<std::size_t> nodeNamed(const ThreeTree& tree, const std::string& name) {
    if (name.empty())
        return std::nullopt;
    std::optional<std::size_t> found;
    tree.traverse([&](std::size_t o) {
        if (!found && tree.objects[o].name == name)
            found = tree.objects[o].node;
    });
    for (const std::string& key : nameKeys(name))
        tree.traverse([&](std::size_t o) {
            if (!found && std::ranges::count(nameKeys(tree.objects[o].name), key) > 0)
                found = tree.objects[o].node;
        });
    return found;
}

double stepped(double now, double to, double seconds, double takes) {
    if (!(takes > 1e-4) || !(seconds > 0.0))
        return to;
    const double most = seconds / takes;
    const double left = to - now;
    return std::abs(left) <= most ? to : now + std::copysign(most, left);
}

} // namespace

CarExtras::CarExtras(const Model& model) {
    const ThreeTree tree = threeTree(model, "");
    const Json effects = effectsIn(carNotes(model, tree));
    findSwitches(effects, 0, switches_.there);
    for (const Json& entry : entriesIn(effects, "extraSwitches")) {
        const std::string slot = textIn(entry, "slot");
        if (slot.size() != 1 || slot[0] < 'a' || slot[0] > 'h')
            continue;
        const auto which = static_cast<std::size_t>(slot[0] - 'a');
        switches_.there[which] = true;
        switches_.on[which] = jsTruthy(entry, "defaultOn");
    }

    // Those on the switches first, for a wing to be known as one of them
    std::vector<bool> switched(model.nodes.size(), false);
    const auto add = [&](const Json& entry, bool wing) {
        Json read = entry;
        read["inputThreshold"] = entry.value("minInput", Json());
        read["inputMax"] = entry.value("maxInput", Json());
        Part part;
        part.signal = CarSignal::in(read);
        part.signal.onlyWithHeadlights = false;
        const Source source = part.signal.source;
        if (wing && source == Source::Speed) {
            part.signal.low = numberIn(entry, "minInput").value_or(80.0);
            part.signal.high = numberIn(entry, "maxInput").value_or(220.0);
        }
        if (wing && source == Source::Brake) {
            const std::optional<double> from = numberIn(entry, "minInput");
            if (from && *from > 1.5) {
                part.brakesFrom = *from;
                part.brakesTo = numberIn(entry, "maxInput").value_or(std::max(*from + 40.0, 140.0));
            } else {
                part.byPedal = true;
                part.signal.low = from.value_or(0.1);
                part.signal.high = numberIn(entry, "maxInput").value_or(0.85);
            }
        }
        part.takes = numberIn(entry, "durationS").value_or(0.0);
        part.loops = jsTruthy(entry, "loop");
        const bool follows = source == Source::Rpm || source == Source::Speed || source == Source::Throttle ||
                             source == Source::Steering || source == Source::Turbo ||
                             source == Source::WaterTemperature || source == Source::OilTemperature ||
                             (wing && source == Source::Brake);
        part.eased = !part.loops && !follows;

        const std::string name = textIn(entry, "clipName");
        auto found = std::ranges::find(model.animations, name, &Animation::name);
        if (found == model.animations.end())
            found = std::ranges::find(model.animations, lowerCase(name),
                                      [](const Animation& a) { return lowerCase(a.name); });
        std::vector<std::size_t> moves;
        if (!name.empty() && found != model.animations.end()) {
            part.clip = clipOf(model, found->name, std::vector<bool>(model.nodes.size(), true));
            for (const Clip::Track& track : part.clip.tracks) {
                part.rest.push_back(takenApart(model.nodes[track.node].local));
                moves.push_back(track.node);
            }
        } else if (entry.contains("procedural")) {
            const Json& turned = entry["procedural"];
            const std::optional<std::size_t> node = nodeNamed(tree, textIn(turned, "node"));
            if (!node)
                return;
            part.node = *node;
            const auto axis = threeIn(turned, "axis").value_or(std::array{1.0, 0.0, 0.0});
            const Vector3 about{axis[0], axis[1], axis[2]};
            part.axis = lengthSquared(about) < 1e-8 ? Vector3{1.0, 0.0, 0.0} : normalized(about);
            part.angle = numberIn(turned, "angleDeg").value_or(0.0) * (std::numbers::pi / 180.0);
            const auto way = threeIn(turned, "translate").value_or(std::array{0.0, 0.0, 0.0});
            part.way = {way[0], way[1], way[2]};
            part.rest.push_back(takenApart(model.nodes[*node].local));
            moves.push_back(*node);
        } else {
            return;
        }
        if (wing && std::ranges::any_of(moves, [&](std::size_t node) { return switched[node]; }))
            return;
        if (source == Source::Switch) {
            for (const std::size_t node : moves)
                switched[node] = true;
            const std::string kind = textIn(entry, "kind");
            if (kind == "door" || kind == "hood" || kind == "boot")
                switches_.opens[part.signal.which] = true;
        }
        parts_.push_back(std::move(part));
    };
    for (const bool wings : {false, true})
        for (const Json& entry : entriesIn(effects, "animations")) {
            const std::string kind = textIn(entry, "kind");
            if (kind != "wiper" && (kind == "wing") == wings)
                add(entry, wings);
        }
}

double CarExtras::wanted(const Part& part, const CarReadings& car, const CarSurroundings& around) {
    CarSignal signal = part.signal;
    signal.inverted = false;
    double out = 0.0;
    if (part.brakesFrom > 0.0)
        out = car.brake > 0.2 ? between0And1(car.brake) * share(car.speedKmh, part.brakesFrom, part.brakesTo)
                              : 0.0;
    else if (part.byPedal)
        out = share(car.brake, signal.low, signal.high);
    else
        out = signal.level(car, around);
    return part.signal.inverted ? 1.0 - between0And1(out) : out;
}

std::vector<CarDriver::Posed> CarExtras::pose(Memory& memory, const CarReadings& car,
                                              const CarSurroundings& around, double seconds) const {
    memory.at.resize(parts_.size(), 0.0);
    const double passed = seconds > 0.0 ? std::min(kLongest, seconds) : 0.0;
    std::vector<CarDriver::Posed> out;
    for (std::size_t i = 0; i < parts_.size(); i++) {
        const Part& part = parts_[i];
        double& at = memory.at[i];
        const double to = wanted(part, car, around);
        if (part.loops) {
            const double round = std::max(0.05, part.takes > 0.0 ? part.takes : 1.0);
            at = to > 0.05 ? std::fmod(at + passed / round * to, 1.0)
                           : stepped(at, 0.0, passed, std::min(round, 0.5));
        } else {
            at = stepped(at, to, passed, part.takes);
        }
        const double held = between0And1(at);
        const double moved = part.eased ? held * held * (3.0 - 2.0 * held) : held;
        for (std::size_t t = 0; t < part.clip.tracks.size(); t++) {
            Placement place = part.rest[t];
            sample(part.clip.tracks[t].channels, moved * part.clip.duration, place);
            out.push_back({part.clip.tracks[t].node, placement(place.position, place.turn, place.scale)});
        }
        if (part.clip.tracks.empty()) {
            const Placement& rest = part.rest.front();
            out.push_back(
                {part.node, placement(rest.position + part.way * moved,
                                      rest.turn * aroundAxis(part.axis, part.angle * moved), rest.scale)});
        }
    }
    return out;
}

} // namespace lcd
