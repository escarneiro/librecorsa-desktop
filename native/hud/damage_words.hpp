#pragma once

#include "sim/car_damage.hpp"

#include <string>

/// The words for a car's damage: its panel, and the alert after a hit (the web's `damage-words.ts`)
namespace lcd::hud {

/// The part that is worst off
/// @param open an open-wheeler, which has wings and a floor; else a closed car's bodywork
std::string worstPart(const DamageReading& damage, bool open);

struct DamageAlertWords {
    std::string badge;
    std::string title;
    std::string detail;
    bool puncture = false;
};
DamageAlertWords damageAlertWords(const DamageAlert& alert, bool open);

} // namespace lcd::hud
