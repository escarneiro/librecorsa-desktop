#pragma once

#include "sim/setup_data.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>

/// Four sets of the car's dials that one press puts on (the web's multi-position switch,
/// `live-tuner-presets.ts`)
namespace lcd {

struct TunerPreset {
    std::string id;
    std::string name;
    std::string shortLabel;
    /// Those it leaves alone are missing
    GarageTuner dials{};
    // Of cars that this program doesn't drive yet: only kept
    std::string ersMode;
    std::optional<double> driveMode;

    bool operator==(const TunerPreset&) const = default;
};
inline constexpr std::size_t kTunerPresets = 4;
using TunerPresets = std::array<TunerPreset, kTunerPresets>;
/// Quali, Race, Out Lap and Wet / Save
const TunerPresets& usualTunerPresets();

/// A dial's value held to its range and rounded, as a preset keeps it; nothing for what is no number
std::optional<double> keptDial(TunerDial dial, double value);

/// What a preset sets on a car: only the dials that it has
/// @param car DrivenCar::tuner
GarageTuner presetFor(const TunerPreset& preset, const GarageTuner& car);
/// The one that the car's dials are at, the first of several
std::optional<std::size_t> matchingPreset(const TunerPresets& presets, const GarageTuner& car);
/// The preset with the car's dials as they are now
TunerPreset capturedPreset(const TunerPreset& preset, const GarageTuner& car);

} // namespace lcd
