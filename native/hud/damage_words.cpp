#include "hud/damage_words.hpp"

#include "core/js_text.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace lcd::hud {

std::string worstPart(const DamageReading& damage, bool open) {
    const std::array<std::pair<const char*, double>, 4> parts{
        {{open ? "Front wing" : "Front aero", damage.front},
         {open ? "Rear wing" : "Rear aero", damage.rear},
         {open ? "Floor" : "Bodywork", std::max(damage.left, damage.right)},
         {"Suspension", std::ranges::max(damage.suspension)}}};
    // The first of those that are as bad
    return std::ranges::max_element(parts, {}, [](const auto& part) { return part.second; })->first;
}

DamageAlertWords damageAlertWords(const DamageAlert& alert, bool open) {
    using Kind = DamageAlert::Kind;
    DamageAlertWords out{"Damage", "", js::text(alert.overall) + "% damage", false};
    switch (alert.kind) {
    case Kind::Out:
        out.title = "Terminal damage";
        break;
    case Kind::Puncture: {
        constexpr std::array<const char*, kWheels> places{"Front-left", "Front-right", "Rear-left",
                                                          "Rear-right"};
        out.badge = "Puncture";
        out.title = std::string(places[alert.wheel.value_or(0)]) + " puncture";
        out.detail = "Severe grip loss \u00b7 " + out.detail;
        out.puncture = true;
        break;
    }
    case Kind::Steering:
        out.title = alert.pull == DamagePull::Right ? "Steering damage: pulling right"
                                                    : "Steering damage: pulling left";
        break;
    case Kind::Suspension:
        out.title = "Suspension damage";
        break;
    case Kind::Front:
        out.title = open ? "Front wing damage" : "Front aero damage";
        break;
    case Kind::Rear:
        out.title = open ? "Rear wing damage" : "Rear aero damage";
        break;
    case Kind::Side:
        out.title = open ? "Floor damage" : "Bodywork damage";
        break;
    }
    return out;
}

} // namespace lcd::hud
