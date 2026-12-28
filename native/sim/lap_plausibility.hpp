#pragma once

#include <span>
#include <string_view>

/// Whether a lap from a file can have been driven (the web's lap-plausibility.ts, which its boards run on
/// every lap sent to them): it ends where it began, its speeds, places and distances tell the same story, and
/// the car gains speed no faster than it can. It stops the cheap fake, not a careful one.
namespace lcd {

struct LapCheck {
    /// A hill climb: it ends elsewhere, and starts standing
    bool open = false;
    /// The web's model, "" for any
    std::string_view vehicle;
};

/// @param data as `LapRecording::data`
/// @return "" when all agrees, else what doesn't, in the web's words
std::string_view lapProblem(std::span<const double> data, const LapCheck& check = {});

/// How fast the car gained speed at its third best stretch, in g; 0 for a lap too short
double sustainedGain(std::span<const double> data);

} // namespace lcd
