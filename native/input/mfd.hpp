#pragma once

#include "input/button_actions.hpp"
#include "sim/car_data.hpp"
#include "sim/pit_plans.hpp"
#include "sim/setup_data.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

/// The in-car menu (the web's MFD: `mfd-tabs.ts`, `mfd-input.ts`): its tabs, what each press does, and the
/// car's dials. The Car tab has the car's own dials, Pit the next stop (`sim/pit_plans`), where there is a pit
/// lane, and Info its read-only sheets.
namespace lcd {

enum class MfdTab { Car, Pit, Info };
/// The last is there with some HUD layouts only
enum class MfdSheet { Relative, Standings, Tyres, Energy, Radar };
inline constexpr std::array kUsualSheets{MfdSheet::Relative, MfdSheet::Standings, MfdSheet::Tyres};
/// NextTab walks the tabs, Toggle opens or closes. The four ways mean the same on every tab: up and down pick
/// a row, left and right change it
enum class MfdPress { Up, Down, Left, Right, NextTab, Toggle };

/// A dial of the Car tab. The web has another for electric cars, which none here is
enum class CarDial {
    BrakeBias,
    Traction,
    Abs,
    /// A single-seater's way with its battery
    Energy,
    /// How much an electric motor helps, and how much it brakes
    MotorDrive,
    EngineMap,
    TractionCut,
    TractionSlip,
    MotorCharge,
    DiffEntry,
    DiffMid,
    DiffExit,
    /// No dial: the presets of several
    Preset
};
/// The steps of a hybrid's two dials (kW); empty for other cars
struct MotorSteps {
    std::vector<double> drive;
    std::vector<double> charge;

    bool operator==(const MotorSteps&) const = default;
};
MotorSteps motorStepsOf(const CarData& car);

/// Turned less often than every few laps: under a heading of their own
bool isRare(CarDial dial);
/// The web's name for it, by which its words are found
const char* idOf(CarDial dial);

/// Those that a car has, the everyday ones first
/// @param tuner DrivenCar::tuner: a car without a dial has no value for it
std::vector<CarDial> carDials(const GarageTuner& tuner, bool presets, const MotorSteps& motor = {});

/// One step left (-1) or right (+1): what to set, or nothing at the end of its range, and for the presets
std::optional<GarageTuner> dialStep(const GarageTuner& tuner, CarDial dial, int way,
                                    const MotorSteps& motor = {});

/// How much of its bar is filled, 0 to 1, and in how many pieces it is drawn
struct DialFill {
    double share = 0.0;
    int pieces = 0;
};
DialFill dialFill(const GarageTuner& tuner, CarDial dial, const MotorSteps& motor = {});
/// The dial's value as it is written: "56.5", "4", "OFF", "M2 · RACE"; empty for the presets
std::string dialText(const GarageTuner& tuner, CarDial dial);
/// What it is called, its short name, and what turning it left and right does
struct DialWords {
    const char* title;
    const char* brief;
    const char* low;
    const char* high;
};
const DialWords& wordsOf(CarDial dial);
/// The closed menu's line: "TC1 4 · TC2 6", "ABS 3", "BB 56.5"
std::vector<std::string> dialsSummary(const GarageTuner& tuner);
/// It is at "OFF"
bool isOff(const GarageTuner& tuner, CarDial dial);

struct MfdNav {
    bool folded = false;
    MfdTab tab = MfdTab::Info;
    /// The cursor on the Car tab
    int row = 0;
    /// And on the Pit tab
    int pitRow = 0;
    MfdSheet sheet = MfdSheet::Relative;
    /// Of the standings: lines away from the player
    int scroll = 0;

    bool operator==(const MfdNav&) const = default;
};

struct MfdMove {
    MfdNav nav;
    /// The dial or the stop's choice at the cursor is to be turned this way, or 0
    int turns = 0;
};
/// What a press does. One on a closed menu only opens it: it never changes the car
/// @param rows how many dials the car has
/// @param pit whether there is a Pit tab
/// @param scrolls how far the standings go up and down
/// @param sheets those of the Info tab, in its order
MfdMove mfdPress(MfdNav nav, MfdPress press, int rows, bool pit = false, std::array<int, 2> scrolls = {},
                 std::span<const MfdSheet> sheets = kUsualSheets);

/// The four ways' buttons, which repeat while they are held
class MfdRepeat {
public:
    /// @param active whether the car is driven, not in a menu. What is held through a menu never fires
    std::vector<MfdPress> update(const ButtonActions::Frame& buttons, double nowMs, bool active);

private:
    std::array<std::optional<double>, 4> next_{};
};

/// The menu's own button: let go, it walks the tabs; held for 450 ms, it opens or closes the menu
class MfdButton {
public:
    std::optional<MfdPress> update(const ButtonActions::Frame& buttons, double nowMs, bool active);

private:
    std::optional<double> since_;
};

/// The way that a typed character works: that of a dial's original key (= − , .), wherever this keyboard
/// prints it, while the player leaves the dial on that key. None for a key that works a dial by its place
/// already.
/// @param character what the key types, UTF-8
std::optional<MfdPress> pressTyped(const KeyBindings& keys, const std::string& character,
                                   const std::string& code);
/// What a dial's own original key is shown as, or empty for any other
std::string originalDialLabel(KeyAction action, const std::string& code);

} // namespace lcd
