#include "content/car_dents.hpp"

#include "content/extfx_values.hpp"
#include "content/three_tree.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>

namespace lcd {

namespace {

using Json = nlohmann::json;

/// Of a longer frame, no more goes by
constexpr double kLongest = 0.1;
/// Less than this can't be seen
constexpr double kLeast = 0.004;
/// A panel that is this much less bent than a moment ago was repaired: it is back at once
constexpr double kRepaired = 0.1;
constexpr double kTiltDeg = 5.5;

double share(double v) {
    return v <= 0.0 ? 0.0 : v >= 1.0 ? 1.0 : v;
}

} // namespace

CarDents::CarDents(const Model& model) {
    const ThreeTree tree = threeTree(model, "");
    const Json effects = effectsIn(carNotes(model, tree));
    double index = -1.0;
    for (const Json& entry : entriesIn(effects, "physicsMeshFx")) {
        index += 1.0;
        const std::string kind = textIn(entry, "kind");
        if (kind != "deforming_hood" && kind != "deforming_rear")
            continue;
        Panel panel;
        for (const std::string& name : textsIn(entry, "nodes")) {
            const std::optional<std::size_t> node = nodeNamed(tree, name);
            if (node && std::ranges::count(panel.nodes, *node, &Panel::Node::node) == 0)
                panel.nodes.push_back({*node, model.nodes[*node].local});
        }
        if (panel.nodes.empty())
            continue;
        panel.rear = kind == "deforming_rear";
        const auto axis = threeIn(entry, "axis").value_or(std::array{0.0, 1.0, 0.0});
        const Vector3 along{axis[0], axis[1], axis[2]};
        panel.lifts = lengthSquared(along) < 1e-8 ? Vector3{0.0, 1.0, 0.0} : normalized(along);
        panel.tiltsAbout = normalized(cross(
            panel.lifts, std::abs(panel.lifts.y) > 0.9 ? Vector3{1.0, 0.0, 0.0} : Vector3{0.0, 1.0, 0.0}));
        panel.size = js::max(numberIn(entry, "amplitudeM").value_or(0.0), 0.005);
        const double rattles = numberIn(entry, "frequencyHz").value_or(0.0);
        panel.rattles = rattles > 0.0 ? rattles : 12.0;
        panel.phase = index * 1.73;
        panels_.push_back(std::move(panel));
    }
}

std::vector<CarDriver::Posed> CarDents::pose(Memory& memory, const CarReadings& car, double seconds,
                                             std::span<const CarDriver::Posed> moved) const {
    if (memory.all.size() != panels_.size()) {
        memory.all.clear();
        for (const Panel& panel : panels_)
            memory.all.push_back({0.0, panel.phase});
    }
    const double passed = seconds > 0.0 ? js::min(kLongest, seconds) : 0.0;
    std::vector<CarDriver::Posed> out;
    for (std::size_t i = 0; i < panels_.size(); i++) {
        const Panel& panel = panels_[i];
        auto& [bent, phase] = memory.all[i];
        const double to = share(panel.rear ? car.brokenRear : car.brokenFront);
        if (to < bent - kRepaired)
            bent = to;
        else if (passed > 0.0)
            bent = lagged(bent, to, passed, 0.08, 0.15);
        if (bent < kLeast)
            continue;
        const double fast = share(js::max(0.0, car.speedKmh) / 200.0);
        phase = std::fmod(phase + passed * panel.rattles * std::numbers::pi * 2.0, std::numbers::pi * 200.0);
        const double rattle = fast > 0.05 ? js::sin(phase) * panel.size * 0.6 * bent * fast : 0.0;
        const Vector3 lifted = panel.lifts * (panel.size * 5.0 * bent + rattle);
        const double tilt =
            kTiltDeg * bent * (panel.rear ? 1.0 : -1.0) * (std::numbers::pi / 180.0) + rattle * 0.5;
        const Quaternion turned = aroundAxis(panel.tiltsAbout, tilt);
        for (const Panel::Node& one : panel.nodes) {
            // From where it is by now, bent by another entry of the list too
            const Matrix* from = &one.rest;
            for (const CarDriver::Posed& p : moved)
                if (p.node == one.node)
                    from = &p.local;
            for (const CarDriver::Posed& p : out)
                if (p.node == one.node)
                    from = &p.local;
            const Placement is = takenApart(*from);
            out.push_back({one.node, placement(is.position + lifted, is.turn * turned, is.scale)});
        }
    }
    return out;
}

} // namespace lcd
