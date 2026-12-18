#pragma once

#include "hud/hud_format.hpp"

#include <array>
#include <optional>
#include <string>

/// What the web version's default HUD layout, Blade (`BladeHud.tsx`), shows of the car and the lap, worked out as
/// its parts do: the text, and each part's colour by its meaning (the palette is the drawing's). For now its
/// speed, gear, rev lights, revs and delta in the instrument across the bottom, and the lap timing at the top right.
/// Not yet: tyres, fuel, electronics, the order window, the map, the sectors' row, the inputs.
namespace lcd::hud {

/// The palette's colours by meaning (`globals.css`, `palette.css`)
enum class Tone { Chalk, Slate, Gain, Loss, Best, Caution, Red, Green, Yellow, Shift };

/// The car and its lap, as the HUD reads them (the web's telemetry)
struct BladeInputs {
    /// Forward, 0 in reverse
    double speedKmh = 0.0;
    double gear = 0.0;
    /// The telemetry's revs: Math.round of the engine's
    double rpm = 0.0;
    /// First light and all lit (`CarData::revLights`)
    std::array<double, 2> revRange{};
    /// To the best lap, none before one (or on the out-lap)
    std::optional<double> deltaS;
    double currentLapTimeMs = 0.0;
    bool outLap = false;
    std::optional<double> lastLapTimeMs;
    std::optional<double> bestLapTimeMs;
    /// The last lap counted
    bool lastLapValid = true;
    /// The running lap won't count
    bool lapInvalid = false;
    std::array<std::optional<double>, 3> bestSectorTimesMs;
    SpeedUnit unit = SpeedUnit::Kmh;
};

/// The rev lights on each side of the gear, filling from the ends in towards it
inline constexpr int kRevLeds = 8;

struct BladeReadings {
    std::string speed;
    std::string speedUnit;
    std::string gear;
    /// At the shift point: the gear's tile and every light in the shift colour
    bool shift = false;
    /// Each light, from the end: lit, and its colour when it is
    std::array<bool, kRevLeds> ledOn{};
    std::array<Tone, kRevLeds> ledTone{};

    /// The delta to the best lap
    std::string delta;
    Tone deltaTone = Tone::Slate;
    /// Its bar: how much of a side it fills (±1 s fills one), 0 for none; gaining fills the left
    double deltaBar = 0.0;
    bool deltaGaining = false;

    /// The engine speed (for a car without a hybrid, in the energy's place)
    std::string rpm;
    /// The bar under it, 0 to 1, and its colour
    double rpmBar = 0.0;
    Tone rpmTone = Tone::Chalk;

    /// The lap timing: the running lap's clock, in the loss colour when the lap won't count
    std::string lapClock;
    bool lapInvalid = false;
    /// What the clock's tag says
    enum class Tag { None, Invalid, OutLap, OnPb } tag = Tag::None;
    std::string last;
    /// In the loss colour: the last lap didn't count
    bool lastInvalid = false;
    /// The track limits' mark before it: it didn't count, and has a time
    bool lastMark = false;
    std::string best;
    Tone bestTone = Tone::Slate;
    std::string optimal;
    bool optimalKnown = false;
    std::string predicted;
    Tone predictedTone = Tone::Slate;
    /// The arrow beside the prediction: none, up (gaining) or down
    int predictedTrend = 0;
};

BladeReadings bladeReadings(const BladeInputs& t);

} // namespace lcd::hud
