#pragma once

#include <array>

/// Where a car's rev lights sit (the web's `rev-range.ts`): the HUD, the car's wheel and the pad all light them by
/// one rule, so they never disagree on where the shift is. A car's range is `CarData::revLights`.
namespace lcd {

/// A rev light's colour band
enum class RevLedBand { Green, Yellow, Red, Shift };

/// The band of light `i` of `count` (15 lights: 5 green, 5 yellow, 3 red, 2 shift)
RevLedBand revLedBand(double i, double count);

struct RevLeds {
    /// How many are lit, from the first
    double lit = 0.0;
    /// At the shift point: every light on
    bool atShift = false;
};

/// `count` lights at `rpm` over a range of first light and all lit (`revLeds`)
RevLeds revLeds(double rpm, const std::array<double, 2>& range, double count);

/// The HUD's shift point: at or past the range's top (`atShiftPoint`)
inline bool atShiftPoint(double rpm, double revFull) {
    return rpm >= revFull;
}

} // namespace lcd
