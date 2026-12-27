#pragma once

#include "hud/hud_format.hpp"
#include "sim/car_recovery.hpp"
#include "sim/pit_plans.hpp"
#include "sim/pit_stop.hpp"

#include <array>
#include <optional>
#include <string>

/// The words of a stop: the in-car menu's Pit tab, the pill at the HUD's top centre, and the way out for a car that
/// can't go on (the web's `mfd/PitTab.tsx`, `PitStopOverlay.tsx` and `RecoveryPrompt.tsx`).
///
/// For later: retiring from a race.
namespace lcd::hud {

/// "Soft", as the player reads it
const char* compoundName(CompoundSlot compound);

struct PitSheet {
    /// "Plan A", or "Custom"
    std::string plan;
    /// "On", "On +3.4 s" or "Off"
    std::string repair;
    /// The crew has something to repair, and will
    bool repairs = false;
    /// "No stops", "1 stop"; in a race that asks for some, "1 of 2 stops"
    std::string stops;
    /// Some are still to be made
    bool owes = false;
    /// A race asks for two dry compounds: whether they were used
    std::optional<bool> twoCompounds;
    std::string damage;
    /// "Hard · Stop ≈2.6 s"
    std::string foot;
};
PitSheet pitSheet(const PitReading& pit, const PitPlans& plans);
/// The closed menu's: "Boxing", or how many stops there were
std::string pitSummary(const PitReading& pit);

struct PitPill {
    /// How it is meant: its badge's and its ring's colour
    enum class Tone { Neutral, Info, Good, Warn, Bad };
    Tone tone = Tone::Neutral;
    Tone ring = Tone::Neutral;
    std::string badge;
    /// The badge has a tick, not the pit lane's sign
    bool done = false;
    std::string line;
    /// At its end, small
    std::string side;
    /// Smaller still: the limiter's key
    std::string key;
    /// The line says that it is high time
    bool urgent = false;
    /// The side is a fault
    bool fault = false;
    /// The crew works: how much is done, 0 to 1, and what it fits
    std::optional<double> work;
    CompoundSlot compound = CompoundSlot::Soft;
};
/// None while there is nothing to say
/// @param kmh either way
/// @param limiterKey as it is called, or empty
/// @param lastLaps the race has this lap and at most one more
std::optional<PitPill> pitPill(const PitReading& pit, double kmh, SpeedUnit unit, const std::string& limiterKey,
                               bool lastLaps = false);

struct RecoveryWords {
    std::string title;
    std::string detail;
    /// The button's, once the tow is offered: "Tow to pit · 20 s"
    std::string tow;
    /// It can't go on, not only for now
    bool alarm = false;
    /// A tow is under way
    bool towed = false;
    /// The engine stalled: say how to start it again
    bool stalled = false;
};
/// None while the car can go on
std::optional<RecoveryWords> recoveryWords(const RecoveryReading& recovery);

} // namespace lcd::hud
