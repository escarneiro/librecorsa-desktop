#pragma once

#include "sim/driver_head.hpp"

namespace lcd {

/// Looking around with a gamepad's right stick (the web's `free-look.ts`)
struct FreeLookTuning {
    /// 0.5 to 1.5 times the usual angles
    double range = 1.0;
    /// Up looks down
    bool invertY = false;
};

/// Where the head turns to for the stick's place: x + to the right, y + down. The stick's length has one
/// curve, so a slanted push turns and tilts it together.
LookAngles stickToLook(double x, double y, const FreeLookTuning& tuning);

} // namespace lcd
