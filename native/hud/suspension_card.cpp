#include "hud/suspension_card.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

namespace lcd::hud {

SuspensionCard suspensionCard(const DriveState& car) {
    SuspensionCard out;
    const ChassisReading& chassis = car.chassis;
    for (std::size_t i = 0; i < kWheels; i++) {
        const double gap = chassis.stopGaps[i];
        const double used = chassis.gripUsed[i];
        out.wheels[i] = {.slip = js::toFixed(car.slips[i].ratio * 100.0, 1),
                         .gap = js::toFixed(gap * 1000.0, 1),
                         .gapTone = gap < 0.0     ? Tone::Loss
                                    : gap < 0.002 ? Tone::Caution
                                                  : Tone::Slate,
                         .grip = js::text(js::round(clamp(used, 0.0, 1.5) * 100.0)) + "%",
                         .gripTone = used >= 1.0    ? Tone::Loss
                                     : used >= 0.85 ? Tone::Caution
                                                    : Tone::Chalk,
                         .fill = clamp(used, 0.0, 1.0)};
    }
    out.height = js::toFixed(chassis.height * 1000.0, 0) + " mm";
    out.balance = js::toFixed(chassis.balance, 1) + "%";
    out.locking = js::text(js::round(chassis.locking)) + " Nm";
    out.traction = car.traction < 0.98;
    out.abs = car.brakes < 0.98;
    out.wall = chassis.wall;
    return out;
}

} // namespace lcd::hud
