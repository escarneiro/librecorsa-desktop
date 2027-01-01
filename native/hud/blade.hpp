#pragma once

#include "hud/hud_format.hpp"
#include "hud/tyre_card.hpp"
#include "sim/drive_state.hpp"

#include <array>
#include <optional>
#include <string>

/// What the web version's default HUD layout, Blade (`BladeHud.tsx`), shows of the car and the lap, worked
/// out as its parts do: the text, and each part's colour by its meaning (the palette is the drawing's): the
/// instrument across the bottom, with tyres, fuel, speed, gear, rev lights, delta, revs and electronics, and
/// the lap timing at the top right. The order window and the map are elsewhere (`race_tables`, `hud_map`).
namespace lcd::hud {

/// The palette's colours by meaning (`globals.css`, `palette.css`)
enum class Tone { Chalk, Slate, Gain, Loss, Best, Caution, Red, Green, Yellow, Shift, Info, Dim };

/// What a hybrid's battery is doing (the web's `ErsState`)
enum class EnergyState { Neutral, Deploy, Braking, LiftCoast, SuperClip, Trickle, Clipped, Boost, Overtake };
/// @param power the electric motor's (kW, below 0 when it charges)
/// @param throttle, brake the pedals, 0 to 1
/// @param boost a single-seater's, or null
EnergyState energyStateOf(double power, double throttle, double brake, double speedKmh,
                          const BoostReading* boost = nullptr);

/// The state held for a moment, so that one frame between two others doesn't flicker
class HeldEnergy {
public:
    EnergyState update(EnergyState now, double milliseconds);
    void reset() { shown_.reset(); }

private:
    std::optional<EnergyState> shown_;
    EnergyState next_ = EnergyState::Neutral;
    double since_ = 0.0;
};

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
    /// The lap that `deltaS` is to, when it isn't `bestLapTimeMs`: a best kept from another day
    std::optional<double> deltaLapTimeMs;
    double currentLapTimeMs = 0.0;
    bool outLap = false;
    std::optional<double> lastLapTimeMs;
    std::optional<double> bestLapTimeMs;
    /// The last lap counted
    bool lastLapValid = true;
    /// The running lap won't count
    bool lapInvalid = false;
    std::array<std::optional<double>, 3> bestSectorTimesMs;
    /// The last time through each, 0 before; and the one that the car is in, from 1
    std::array<double, 3> sectorTimesMs{};
    int currentSector = 1;
    SpeedUnit unit = SpeedUnit::Kmh;
    TemperatureUnit temperature = TemperatureUnit::Celsius;

    /// The front left first (°C, %)
    std::array<double, 4> tyreTemps{};
    std::array<double, 4> tyreWear{};
    std::array<double, 2> tyreWindow{85.0, 105.0};
    std::array<bool, 4> punctured{};
    CompoundSlot compound = CompoundSlot::Soft;

    /// kg, and in a lap once one was measured
    double fuel = 0.0;
    std::optional<double> fuelPerLap;

    /// 0 is off
    double tractionLevel = 0.0;
    double absLevel = 0.0;
    /// At the front (%)
    double brakeBias = 0.0;
    double engineMap = 1.0;
    /// They work right now
    bool tractionCuts = false;
    bool absCuts = false;

    /// A hybrid's
    struct Energy {
        /// Percent
        double charge = 0.0;
        EnergyState state = EnergyState::Neutral;
        /// A single-seater's boost and overtake mode, and its way with the battery
        std::optional<BoostReading> boost{};
        std::optional<EnergyMode> mode{};
    };
    std::optional<Energy> energy;

    /// In a race against others
    struct Race {
        /// The best lap of anybody in it (ms)
        std::optional<double> best;
        /// The lights are out, and the player has not seen the flag
        bool running = false;
        /// Of a race over laps; and the player's, from 1
        std::optional<int> laps;
        int lap = 1;
        /// Of the lap, 0 to 1
        double progress = 0.0;
    };
    std::optional<Race> race;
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

    /// A hybrid's battery: percent, its bar from 0 to 1, and a word for what it is doing, or none
    struct Energy {
        std::string charge;
        double bar = 0.0;
        Tone tone = Tone::Info;
        /// "ERS · Attack"
        std::string title;
        std::string word;
        Tone wordTone = Tone::Info;
        /// How the word stands: as text, on a plate of its colour, in a frame, or crossed out
        enum class Look { Text, Plate, Frame, Crossed };
        Look look = Look::Text;

        bool operator==(const Energy&) const = default;
    };
    std::optional<Energy> energy;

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

    struct Sector {
        /// The time through it, or so far; dim while there is none
        std::string time;
        bool lit = false;
        /// "S1", "S1 best", "S1 PB", "S1 +0.21"
        std::string tag;
        /// Once it is done: the best, one's own best, or slower
        std::optional<Tone> mark;
        /// How far through it the car is, against its best time there
        double fill = 0.0;

        bool operator==(const Sector&) const = default;
    };
    std::array<Sector, 3> sectors;

    std::string compound;
    /// "Life 97%"
    std::string tyreLife;
    Tone tyreLifeTone = Tone::Slate;
    struct Tyre {
        std::string temp;
        Rgb heat;
        /// Outside its window: the number in the heat's colour too
        bool outside = false;
        bool flat = false;

        bool operator==(const Tyre&) const = default;
    };
    std::array<Tyre, 4> tyres;

    std::string fuel;
    /// Not enough for the race, or for a lap
    bool fuelShort = false;
    /// "4.2 laps", and whether it is known
    std::string fuelLaps;
    bool fuelLapsKnown = false;
    /// Laps of it past the flag, "+1.3"; empty while that isn't known
    std::string fuelMargin;
    bool fuelMarginShort = false;

    struct Dial {
        /// "Off" for an aid that the car goes without
        std::string value;
        bool off = false;
        bool working = false;

        bool operator==(const Dial&) const = default;
    };
    Dial traction;
    Dial abs;
    Dial bias;
    Dial engineMap;

    bool operator==(const BladeReadings&) const = default;
};

BladeReadings bladeReadings(const BladeInputs& t);

} // namespace lcd::hud
