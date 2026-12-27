#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

/// What each key and button does, and changing it (the web's `lib/input/bindings.ts`). Keys go by their place
/// on the keyboard, as the browser names them ("KeyW" is second in its row, whatever is printed on it), a
/// gamepad's buttons by the browser's standard numbers, a wheel's by the wheel itself. The actions the port
/// hasn't got yet are kept too, so a settings file made in the web version comes back whole.

namespace lcd {

/// The web's `KEY_ACTIONS`, in its order, then the port's own
enum class KeyAction : std::uint8_t {
    Throttle,
    Brake,
    SteerLeft,
    SteerRight,
    BoostHold,
    BoostLatch,
    Overtake,
    Aero,
    ShiftUp,
    ShiftDown,
    Neutral,
    Camera,
    FreeCamera,
    TvCamera,
    RacingLine,
    Mute,
    NextTrack,
    Autopilot,
    MouseSteer,
    Restart,
    FlyingLap,
    ThrottleHalf,
    BrakeHalf,
    Clutch,
    Handbrake,
    Replay,
    MfdPage,
    Mfd,
    MfdUp,
    MfdDown,
    MfdPrev,
    MfdNext,
    Hud,
    Board,
    GtSimList,
    Headlights,
    HeadlightFlash,
    PitLimiter,
    TowToPit,
    TearOff,
    ExtraA,
    ExtraB,
    DriveMode,
    MpsPresetCycle,
    MpsPreset1,
    MpsPreset2,
    MpsPreset3,
    MpsPreset4,
    /// The computer's use, and the odometer, over the picture
    Usage,
    Odometer,
};
inline constexpr std::size_t kKeyActions = 50;
/// From here on the port's own, which a settings file keeps apart (`desktop.keys`)
inline constexpr std::size_t kWebKeyActions = 48;

/// The web's `PAD_ACTIONS`, in its order: a gamepad's and a wheel's
enum class PadAction : std::uint8_t {
    ShiftUp,
    ShiftDown,
    Neutral,
    Handbrake,
    Boost,
    Overtake,
    Aero,
    Camera,
    FreeCamera,
    TvCamera,
    RacingLine,
    Restart,
    FlyingLap,
    Pause,
    Mfd,
    MfdPage,
    MfdUp,
    MfdDown,
    MfdPrev,
    MfdNext,
    Hud,
    Board,
    Headlights,
    HeadlightFlash,
    PitLimiter,
    TowToPit,
    TearOff,
    ExtraA,
    ExtraB,
    DriveMode,
    MpsPresetCycle,
    MpsPreset1,
    MpsPreset2,
    MpsPreset3,
    MpsPreset4,
};
inline constexpr std::size_t kPadActions = 35;

/// Their names in the settings file
const char* idOf(KeyAction action);
const char* idOf(PadAction action);
std::optional<KeyAction> keyActionOf(const std::string& id);
std::optional<PadAction> padActionOf(const std::string& id);

// ---- Keys ----

/// The keys of each action
using KeyBindings = std::array<std::vector<std::string>, kKeyActions>;

inline std::vector<std::string>& keysOf(KeyBindings& keys, KeyAction action) {
    return keys[static_cast<std::size_t>(action)];
}
inline const std::vector<std::string>& keysOf(const KeyBindings& keys, KeyAction action) {
    return keys[static_cast<std::size_t>(action)];
}

/// Keys the settings show for an action; a file may have up to four
inline constexpr std::size_t kKeySlots = 2;

/// Driving on W, A, S and D or on the arrows
enum class KeyLayout { Wasd, Arrows };
const KeyBindings& keyLayout(KeyLayout layout);
/// The layout these are, if they are one
std::optional<KeyLayout> matchKeyLayout(const KeyBindings& keys);

/// Keys that can't be given to an action: Esc, / (the web's list of keys) and F11 (the port's full screen)
bool isReservedKey(const std::string& code);

/// What each key does. The MFD's four dials come last: a key they share does the other action.
std::map<std::string, KeyAction> keyLookup(const KeyBindings& keys);

/// Puts a key into an action's slot. Another action that had it gets the key it replaces, or loses it.
KeyBindings rebindKey(const KeyBindings& keys, KeyAction action, std::size_t slot, const std::string& code);
KeyBindings clearKey(const KeyBindings& keys, KeyAction action, std::size_t slot);

/// A file from before the MFD's dials were bindings had them on these
const char* originalDialKey(KeyAction action);

/// What to call a key: what it prints on this keyboard, else what it prints on an American one, else its name
/// @param printed the character on it, UTF-8; empty where unknown
std::string keyLabel(const std::string& code, const std::string& printed = "");

// ---- A gamepad's buttons ----

/// The browser's standard numbers: 0 ✕, 1 ○, 2 □, 3 △, 4 L1, 5 R1, 6 L2, 7 R2, 8 Create, 9 Options, 10 L3, 11
/// R3, 12 to 15 the D-pad's up, down, left and right, 16 the PS button (A, B, X, Y, LB...)
inline constexpr std::size_t kPadButtons = 17;
inline constexpr int kLeftTriggerButton = 6;
inline constexpr int kRightTriggerButton = 7;
inline constexpr int kLeftStickButton = 10;
inline constexpr int kRightStickButton = 11;

/// The button of each action
using PadButtons = std::array<std::optional<int>, kPadActions>;

inline std::optional<int>& buttonOf(PadButtons& buttons, PadAction action) {
    return buttons[static_cast<std::size_t>(action)];
}
inline std::optional<int> buttonOf(const PadButtons& buttons, PadAction action) {
    return buttons[static_cast<std::size_t>(action)];
}

/// Takes the button from any other action that had it
PadButtons rebindPadButton(const PadButtons& buttons, PadAction action, int button);
PadButtons clearPadButton(const PadButtons& buttons, PadAction action);

// ---- A gamepad's pedals ----

/// Where a pedal is: a button (the triggers are analogue), or one half of a stick's axis
struct PedalSource {
    bool axis = false;
    /// The button, or the axis: 0 and 1 the left stick's x and y, 2 and 3 the right one's
    int number = 0;
    /// Of an axis: -1 up or left, 1 down or right
    int sign = 0;

    bool operator==(const PedalSource&) const = default;
};

enum class PadPedal { Throttle, Brake, Clutch };

struct PedalSources {
    std::optional<PedalSource> throttle;
    std::optional<PedalSource> brake;
    /// None for the car's own clutch
    std::optional<PedalSource> clutch;

    const std::optional<PedalSource>& of(PadPedal pedal) const {
        return pedal == PadPedal::Throttle ? throttle : pedal == PadPedal::Brake ? brake : clutch;
    }
    std::optional<PedalSource>& of(PadPedal pedal) {
        return pedal == PadPedal::Throttle ? throttle : pedal == PadPedal::Brake ? brake : clutch;
    }
    bool operator==(const PedalSources&) const = default;
};

enum class PedalSet {
    Triggers,
    /// The stick that doesn't steer: up is the throttle, down the brake
    Stick,
};

/// Whether an axis is of the stick that steers
bool onSteeringStick(int axis, bool steersRight);
/// The set's throttle and brake
PedalSources pedalSet(PedalSet set, bool steersRight = false);
/// These with the set's throttle and brake
PedalSources withPedalSet(const PedalSources& sources, PedalSet set, bool steersRight);
std::optional<PedalSet> matchPedalSet(const PedalSources& sources, bool steersRight);
/// Pedals moved off the stick that steers onto the other one
PedalSources pedalsOffSteeringStick(const PedalSources& sources, bool steersRight);
/// The pedal on a button
std::optional<PadPedal> pedalOnButton(const PedalSources& sources, int button);
/// The clicks of the sticks that have a pedal: easily pressed with it
std::vector<int> pedalStickClicks(const PedalSources& sources);
/// Actions let go of the buttons that are pedals
PadButtons freePedalButtons(const PadButtons& buttons, const PedalSources& sources);
/// The right stick has a pedal: it can't look around
bool pedalOnRightStick(const PedalSources& sources);

struct PedalRebound {
    /// The stick steers already, or the clutch was put on another pedal: nothing changed
    enum class Refused { No, SteeringStick, OtherPedal } refused = Refused::No;
    /// The pedal that has it
    PadPedal other = PadPedal::Throttle;
    PedalSources sources;
    PadButtons buttons{};
};
/// Puts a pedal somewhere: the throttle and the brake swap, the clutch gives way to them, and an action on
/// that button lets it go
PedalRebound rebindPedal(const PedalSources& sources, const PadButtons& buttons, PadPedal pedal,
                         const PedalSource& source, bool steersRight);

// ---- Both together ----

struct PadLayout {
    const char* id;
    const char* label;
    PedalSet pedals;
    PadButtons buttons;
};
/// The port's own, which a new player gets, and the web's
const std::vector<PadLayout>& padLayouts();
/// The web's "bumper": what a file's gamepad buttons without an action's are made up from
const PadButtons& bumperButtons();
/// Layouts of the web's own past, now another: the file's buttons as they are today
PadButtons withoutRetired(const PadButtons& buttons);
const PadLayout* matchPadLayout(const PadButtons& buttons, const PedalSources& sources, bool steersRight);

inline const PadButtons& defaultPadButtons() {
    return padLayouts().front().buttons;
}
inline PedalSources defaultPedals() {
    return pedalSet(PedalSet::Stick);
}

// ---- A wheel, and what is plugged in beside it ----

/// A button, a hat's direction or an axis of one device. Numbered as SDL does, which is not as a browser
/// does, so the web's own wheel bindings in the file are left alone.
struct WheelButton {
    /// USB vendor and product: "046d:c24f"
    std::string device;
    /// None for a hat's
    int button = -1;
    int hat = -1;
    /// One of SDL's bits: 1 up, 2 right, 4 down, 8 left
    int direction = 0;

    bool operator==(const WheelButton&) const = default;
};
using WheelButtons = std::array<std::optional<WheelButton>, kPadActions>;

/// The Logitech G29's, as the web binds a G29 it hasn't seen before: ✕ the boost, □ the wings, ○ and the
/// D-pad the MFD, △ the view, the paddles the gears, Share a new run and Options the pause menu
const WheelButtons& defaultWheelButtons();

/// A lever or pedal on an axis: its values let go and pulled all the way
struct WheelAxis {
    std::string device;
    int axis = 0;
    double idle = 0.0;
    double full = 1.0;

    bool operator==(const WheelAxis&) const = default;
};

/// The rim's axis: where it rests with the rim straight, and whether turning left raises it
struct WheelRim {
    std::string device;
    int axis = 0;
    double center = 0.0;
    bool invert = false;

    bool operator==(const WheelRim&) const = default;
};

enum class WheelPart { Steer, Throttle, Brake, Clutch, Handbrake };
inline constexpr std::array kWheelParts{WheelPart::Steer, WheelPart::Throttle, WheelPart::Brake,
                                        WheelPart::Clutch, WheelPart::Handbrake};
/// "steer", "throttle" and so on
const char* idOf(WheelPart part);

/// What the player calibrated, each on whichever device. Without one, a wheel we know has its own.
struct WheelAxes {
    std::optional<WheelRim> steer;
    std::optional<WheelAxis> throttle;
    std::optional<WheelAxis> brake;
    std::optional<WheelAxis> clutch;
    std::optional<WheelAxis> handbrake;

    /// Of a part that isn't the rim
    const std::optional<WheelAxis>& pedal(WheelPart part) const;
    std::optional<WheelAxis>& pedal(WheelPart part);
    /// The part's own is forgotten
    void clear(WheelPart part);

    bool operator==(const WheelAxes&) const = default;
};

struct WheelRebound {
    WheelButtons buttons;
    /// Who had it
    std::optional<PadAction> movedFrom;
    /// It is a gear's: bound to neutral it would lose the gear, and both gears together are neutral anyway.
    /// Nothing changed.
    bool gearForNeutral = false;
};
WheelRebound rebindWheelButton(const WheelButtons& buttons, PadAction action, const WheelButton& button);

} // namespace lcd
