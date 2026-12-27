#include "content/bindings.hpp"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace lcd {

namespace {

constexpr std::array<const char*, kKeyActions> kKeyIds{
    "throttle",     "brake",          "steerLeft",  "steerRight", "boostHold",  "boostLatch", "overtake",
    "aero",         "shiftUp",        "shiftDown",  "neutral",    "camera",     "freeCamera", "tvCamera",
    "racingLine",   "mute",           "nextTrack",  "autopilot",  "mouseSteer", "restart",    "flyingLap",
    "throttleHalf", "brakeHalf",      "clutch",     "handbrake",  "replay",     "mfdPage",    "mfd",
    "mfdUp",        "mfdDown",        "mfdPrev",    "mfdNext",    "hud",        "board",      "gtSimList",
    "headlights",   "headlightFlash", "pitLimiter", "towToPit",   "tearOff",    "extraA",     "extraB",
    "driveMode",    "mpsPresetCycle", "mpsPreset1", "mpsPreset2", "mpsPreset3", "mpsPreset4", "usage",
    "odometer"};

constexpr std::array<const char*, kPadActions> kPadIds{
    "shiftUp", "shiftDown",  "neutral",        "handbrake",  "boost",      "overtake",   "aero",
    "camera",  "freeCamera", "tvCamera",       "racingLine", "restart",    "flyingLap",  "pause",
    "mfd",     "mfdPage",    "mfdUp",          "mfdDown",    "mfdPrev",    "mfdNext",    "hud",
    "board",   "headlights", "headlightFlash", "pitLimiter", "towToPit",   "tearOff",    "extraA",
    "extraB",  "driveMode",  "mpsPresetCycle", "mpsPreset1", "mpsPreset2", "mpsPreset3", "mpsPreset4"};

using Keys = std::initializer_list<std::pair<KeyAction, std::vector<std::string>>>;

KeyBindings with(KeyBindings base, Keys keys) {
    for (const auto& [action, codes] : keys)
        keysOf(base, action) = codes;
    return base;
}

KeyBindings wasd() {
    using enum KeyAction;
    // The clutch has no key: the car works its own. The web's reasons for each are in its bindings.ts.
    return with({}, {{Throttle, {"KeyW"}},
                     {Brake, {"KeyS"}},
                     {SteerLeft, {"KeyA"}},
                     {SteerRight, {"KeyD"}},
                     {BoostHold, {"Space", "ShiftLeft", "ShiftRight"}},
                     {BoostLatch, {"KeyB"}},
                     {Overtake, {"KeyZ"}},
                     {Aero, {"KeyX"}},
                     {ShiftUp, {"KeyE"}},
                     {ShiftDown, {"KeyQ"}},
                     {Neutral, {"KeyN"}},
                     {Camera, {"KeyC"}},
                     {FreeCamera, {"F7"}},
                     {TvCamera, {"F8"}},
                     {RacingLine, {"KeyR"}},
                     {Mute, {"KeyM"}},
                     {NextTrack, {"KeyK"}},
                     {Autopilot, {"KeyP"}},
                     {MouseSteer, {"KeyV"}},
                     {Restart, {"Backspace"}},
                     {FlyingLap, {"KeyL"}},
                     {ThrottleHalf, {"KeyF"}},
                     {BrakeHalf, {"KeyG"}},
                     {Handbrake, {"Tab"}},
                     {Replay, {"KeyT"}},
                     {MfdPage, {"Enter", "KeyI"}},
                     {Mfd, {"KeyO"}},
                     {MfdUp, {"ArrowUp"}},
                     {MfdDown, {"ArrowDown"}},
                     {MfdPrev, {"ArrowLeft"}},
                     {MfdNext, {"ArrowRight"}},
                     {Hud, {"KeyH"}},
                     {Board, {"KeyJ"}},
                     {GtSimList, {"Quote"}},
                     {Headlights, {"KeyU"}},
                     {HeadlightFlash, {"KeyY"}},
                     {PitLimiter, {"Backslash"}},
                     {TowToPit, {"Home"}},
                     {TearOff, {"Period"}},
                     {ExtraA, {"Digit1"}},
                     {ExtraB, {"Digit2"}},
                     {DriveMode, {"Semicolon"}},
                     // Free in the web's layouts
                     {Usage, {"F9"}},
                     {Odometer, {"F10"}}});
}

using Buttons = std::initializer_list<std::pair<PadAction, int>>;

PadButtons padWith(Buttons buttons) {
    PadButtons out{};
    for (const auto& [action, button] : buttons)
        buttonOf(out, action) = button;
    return out;
}

/// The same on every layout
PadButtons dialled(PadButtons out) {
    using enum PadAction;
    buttonOf(out, Pause) = 9;
    buttonOf(out, Restart) = 8;
    buttonOf(out, MfdUp) = 12;
    buttonOf(out, MfdDown) = 13;
    buttonOf(out, MfdPrev) = 14;
    buttonOf(out, MfdNext) = 15;
    return out;
}

bool isDial(KeyAction action) {
    return originalDialKey(action) != nullptr;
}

bool has(const std::vector<std::string>& codes, const std::string& code) {
    return std::ranges::find(codes, code) != codes.end();
}

int otherStick(int axis) {
    return axis < 2 ? axis + 2 : axis - 2;
}

} // namespace

const char* idOf(KeyAction action) {
    return kKeyIds[static_cast<std::size_t>(action)];
}
const char* idOf(PadAction action) {
    return kPadIds[static_cast<std::size_t>(action)];
}

std::optional<KeyAction> keyActionOf(const std::string& id) {
    const auto found = std::ranges::find(kKeyIds, id);
    return found == kKeyIds.end() ? std::nullopt
                                  : std::optional(static_cast<KeyAction>(found - kKeyIds.begin()));
}

std::optional<PadAction> padActionOf(const std::string& id) {
    const auto found = std::ranges::find(kPadIds, id);
    return found == kPadIds.end() ? std::nullopt
                                  : std::optional(static_cast<PadAction>(found - kPadIds.begin()));
}

const KeyBindings& keyLayout(KeyLayout layout) {
    using enum KeyAction;
    static const KeyBindings onLetters = wasd();
    static const KeyBindings onArrows = with(onLetters, {{Throttle, {"ArrowUp"}},
                                                         {Brake, {"ArrowDown"}},
                                                         {SteerLeft, {"ArrowLeft"}},
                                                         {SteerRight, {"ArrowRight"}},
                                                         {RacingLine, {"KeyI"}},
                                                         {MfdPage, {"KeyR"}},
                                                         {Mfd, {"Digit3"}},
                                                         {MfdUp, {"KeyW"}},
                                                         {MfdDown, {"KeyS"}},
                                                         {MfdPrev, {"KeyA"}},
                                                         {MfdNext, {"KeyD"}}});
    return layout == KeyLayout::Arrows ? onArrows : onLetters;
}

std::optional<KeyLayout> matchKeyLayout(const KeyBindings& keys) {
    for (const KeyLayout layout : {KeyLayout::Wasd, KeyLayout::Arrows})
        if (keys == keyLayout(layout))
            return layout;
    return std::nullopt;
}

bool isReservedKey(const std::string& code) {
    return code == "Escape" || code == "Slash" || code == "F11";
}

const char* originalDialKey(KeyAction action) {
    switch (action) {
    case KeyAction::MfdUp:
        return "Equal";
    case KeyAction::MfdDown:
        return "Minus";
    case KeyAction::MfdPrev:
        return "Comma";
    case KeyAction::MfdNext:
        return "Period";
    default:
        return nullptr;
    }
}

std::map<std::string, KeyAction> keyLookup(const KeyBindings& keys) {
    std::map<std::string, KeyAction> out;
    for (const bool dials : {false, true})
        for (std::size_t i = 0; i < kKeyActions; i++) {
            const auto action = static_cast<KeyAction>(i);
            if (isDial(action) != dials)
                continue;
            for (const std::string& code : keys[i])
                if (!code.empty())
                    out.try_emplace(code, action);
        }
    return out;
}

KeyBindings rebindKey(const KeyBindings& keys, KeyAction action, std::size_t slot, const std::string& code) {
    if (isReservedKey(code))
        return keys;
    KeyBindings next = keys;
    std::vector<std::string>& own = keysOf(next, action);
    // The key replaced goes to whoever loses theirs, unless another action has it as well
    std::string replaced = slot < own.size() ? own[slot] : "";
    for (std::size_t i = 0; i < kKeyActions; i++)
        if (static_cast<KeyAction>(i) != action && has(keys[i], replaced))
            replaced.clear();
    for (std::size_t i = 0; i < kKeyActions; i++) {
        const auto found = std::ranges::find(next[i], code);
        if (found == next[i].end())
            continue;
        if (static_cast<KeyAction>(i) == action && static_cast<std::size_t>(found - next[i].begin()) == slot)
            return keys;
        // To one action only
        if (!replaced.empty())
            *found = std::exchange(replaced, "");
        else
            next[i].erase(found);
    }
    if (own.size() <= slot)
        own.resize(slot + 1);
    own[slot] = code;
    std::erase(own, "");
    return next;
}

KeyBindings clearKey(const KeyBindings& keys, KeyAction action, std::size_t slot) {
    KeyBindings next = keys;
    std::vector<std::string>& own = keysOf(next, action);
    if (slot < own.size())
        own.erase(own.begin() + static_cast<std::ptrdiff_t>(slot));
    return next;
}

std::string keyLabel(const std::string& code, const std::string& printed) {
    if (code.empty())
        return "—";
    // The digits' row prints other things on some keyboards, and is still called by its digits
    if (code.starts_with("Digit"))
        return code.substr(5);
    if (!printed.empty())
        return printed;
    if (code.starts_with("Key"))
        return code.substr(3);
    if (code.starts_with("Numpad"))
        return "Num " + code.substr(6);
    static const std::map<std::string, std::string> kNames{{"ArrowUp", "↑"},
                                                           {"ArrowDown", "↓"},
                                                           {"ArrowLeft", "←"},
                                                           {"ArrowRight", "→"},
                                                           {"Space", "Space"},
                                                           {"ShiftLeft", "L-Shift"},
                                                           {"ShiftRight", "R-Shift"},
                                                           {"ControlLeft", "L-Ctrl"},
                                                           {"ControlRight", "R-Ctrl"},
                                                           {"AltLeft", "L-Alt"},
                                                           {"AltRight", "R-Alt"},
                                                           {"Backspace", "Bksp"},
                                                           {"CapsLock", "Caps"},
                                                           {"Comma", ","},
                                                           {"Period", "."},
                                                           {"Semicolon", ";"},
                                                           {"Slash", "/"},
                                                           {"Quote", "'"},
                                                           {"BracketLeft", "["},
                                                           {"BracketRight", "]"},
                                                           {"Backslash", "\\"},
                                                           {"Minus", "-"},
                                                           {"Equal", "="},
                                                           {"Backquote", "`"},
                                                           {"Insert", "Ins"},
                                                           {"IntlBackslash", "ISO \\"},
                                                           {"IntlRo", "Ro"},
                                                           {"IntlYen", "Yen"}};
    const auto found = kNames.find(code);
    return found == kNames.end() ? code : found->second;
}

PadButtons rebindPadButton(const PadButtons& buttons, PadAction action, int button) {
    PadButtons next = buttons;
    for (std::optional<int>& b : next)
        if (b == button)
            b.reset();
    buttonOf(next, action) = button;
    return next;
}

PadButtons clearPadButton(const PadButtons& buttons, PadAction action) {
    PadButtons next = buttons;
    buttonOf(next, action).reset();
    return next;
}

bool onSteeringStick(int axis, bool steersRight) {
    return steersRight ? axis == 2 || axis == 3 : axis == 0 || axis == 1;
}

PedalSources pedalSet(PedalSet set, bool steersRight) {
    if (set == PedalSet::Triggers)
        return {.throttle = PedalSource{false, kRightTriggerButton, 0},
                .brake = PedalSource{false, kLeftTriggerButton, 0},
                .clutch = std::nullopt};
    const int upDown = steersRight ? 1 : 3;
    return {.throttle = PedalSource{true, upDown, -1},
            .brake = PedalSource{true, upDown, 1},
            .clutch = std::nullopt};
}

PedalSources withPedalSet(const PedalSources& sources, PedalSet set, bool steersRight) {
    PedalSources out = pedalSet(set, steersRight);
    out.clutch = sources.clutch;
    return out;
}

std::optional<PedalSet> matchPedalSet(const PedalSources& sources, bool steersRight) {
    for (const PedalSet set : {PedalSet::Triggers, PedalSet::Stick})
        if (withPedalSet(sources, set, steersRight) == sources)
            return set;
    return std::nullopt;
}

PedalSources pedalsOffSteeringStick(const PedalSources& sources, bool steersRight) {
    const auto steers = [steersRight](const std::optional<PedalSource>& s) {
        return s && s->axis && onSteeringStick(s->number, steersRight);
    };
    if (!steers(sources.throttle) && !steers(sources.brake) && !steers(sources.clutch))
        return sources;
    PedalSources out = sources;
    for (const PadPedal pedal : {PadPedal::Throttle, PadPedal::Brake, PadPedal::Clutch}) {
        std::optional<PedalSource>& source = out.of(pedal);
        if (!steers(source))
            continue;
        source->number = otherStick(source->number);
        if (pedal != PadPedal::Clutch && source == (pedal == PadPedal::Throttle ? out.brake : out.throttle))
            source->sign = -source->sign;
    }
    // It would open with every press of that pedal
    if (out.clutch && (out.clutch == out.throttle || out.clutch == out.brake))
        out.clutch.reset();
    return out;
}

std::optional<PadPedal> pedalOnButton(const PedalSources& sources, int button) {
    for (const PadPedal pedal : {PadPedal::Throttle, PadPedal::Brake, PadPedal::Clutch})
        if (const auto& s = sources.of(pedal); s && !s->axis && s->number == button)
            return pedal;
    return std::nullopt;
}

std::vector<int> pedalStickClicks(const PedalSources& sources) {
    std::vector<int> out;
    for (const PadPedal pedal : {PadPedal::Throttle, PadPedal::Brake, PadPedal::Clutch}) {
        const auto& s = sources.of(pedal);
        if (!s || !s->axis)
            continue;
        const int click = s->number < 2 ? kLeftStickButton : kRightStickButton;
        if (std::ranges::find(out, click) == out.end())
            out.push_back(click);
    }
    return out;
}

PadButtons freePedalButtons(const PadButtons& buttons, const PedalSources& sources) {
    PadButtons next = buttons;
    for (std::optional<int>& b : next)
        if (b && pedalOnButton(sources, *b))
            b.reset();
    return next;
}

bool pedalOnRightStick(const PedalSources& sources) {
    const std::vector<int> clicks = pedalStickClicks(sources);
    return std::ranges::find(clicks, kRightStickButton) != clicks.end();
}

PedalRebound rebindPedal(const PedalSources& sources, const PadButtons& buttons, PadPedal pedal,
                         const PedalSource& source, bool steersRight) {
    PedalRebound out{.sources = sources, .buttons = buttons};
    if (source.axis && onSteeringStick(source.number, steersRight)) {
        out.refused = PedalRebound::Refused::SteeringStick;
        return out;
    }
    if (pedal == PadPedal::Clutch) {
        for (const PadPedal other : {PadPedal::Throttle, PadPedal::Brake})
            if (sources.of(other) == source) {
                out.refused = PedalRebound::Refused::OtherPedal;
                out.other = other;
                return out;
            }
    } else {
        const PadPedal other = pedal == PadPedal::Throttle ? PadPedal::Brake : PadPedal::Throttle;
        if (sources.of(other) == source)
            out.sources.of(other) = sources.of(pedal);
        if (sources.clutch == source)
            out.sources.clutch.reset();
    }
    out.sources.of(pedal) = source;
    out.buttons = freePedalButtons(buttons, out.sources);
    return out;
}

const PadButtons& bumperButtons() {
    using enum PadAction;
    static const PadButtons buttons = dialled(padWith({{Boost, 0},
                                                       {MfdPage, 1},
                                                       {Aero, 2},
                                                       {Camera, 3},
                                                       {ShiftDown, 4},
                                                       {ShiftUp, 5},
                                                       {Mfd, 10},
                                                       {Hud, 11}}));
    return buttons;
}

const std::vector<PadLayout>& padLayouts() {
    using enum PadAction;
    static const std::vector<PadLayout> layouts{
        // The port's own: the pedals on the right stick (up is the throttle), and GT style's buttons but for
        // the view
        // on △, where the port has had it, so R1 has the wings
        {"desktop", "Right-stick pedals", PedalSet::Stick,
         dialled(padWith({{ShiftUp, 0},
                          {ShiftDown, 2},
                          {Boost, 11},
                          {Camera, 3},
                          {Aero, 5},
                          {Headlights, 10},
                          {MfdPage, 1},
                          {Hud, 4}}))},
        {"gt", "GT style", PedalSet::Triggers,
         dialled(padWith({{ShiftUp, 0},
                          {ShiftDown, 2},
                          {Boost, 11},
                          {Camera, 5},
                          {Aero, 3},
                          {Headlights, 10},
                          {MfdPage, 1},
                          {Hud, 4}}))},
        {"gtClassic", "GT classic", PedalSet::Stick,
         dialled(padWith({{ShiftUp, 7},
                          {ShiftDown, 6},
                          {Boost, 0},
                          {Camera, 5},
                          {Aero, 3},
                          {Mfd, 10},
                          {MfdPage, 1},
                          {Hud, 2}}))},
        {"f1", "Formula style", PedalSet::Triggers,
         dialled(padWith({{ShiftUp, 0},
                          {ShiftDown, 2},
                          {Boost, 1},
                          {Overtake, 4},
                          {Aero, 3},
                          {Camera, 5},
                          {Mfd, 10},
                          {Hud, 11}}))},
        {"forza", "Forza style", PedalSet::Triggers,
         dialled(padWith({{ShiftUp, 1},
                          {ShiftDown, 2},
                          {Boost, 0},
                          {Camera, 5},
                          {Aero, 10},
                          {Mfd, 4},
                          {MfdPage, 3},
                          {Hud, 11}}))},
        {"bumper", "Bumper shift", PedalSet::Triggers, bumperButtons()}};
    return layouts;
}

PadButtons withoutRetired(const PadButtons& buttons) {
    using enum PadAction;
    const auto layout = [](const std::string& id) {
        return std::ranges::find_if(padLayouts(), [&](const PadLayout& l) { return id == l.id; })->buttons;
    };
    // GT style before the headlights took L3
    PadButtons gt = layout("gt");
    buttonOf(gt, Headlights).reset();
    buttonOf(gt, Mfd) = 10;
    if (buttons == gt)
        return layout("gt");
    // Formula style before Overtake took L1
    PadButtons f1 = layout("f1");
    buttonOf(f1, Overtake).reset();
    buttonOf(f1, MfdPage) = 4;
    return buttons == f1 ? layout("f1") : buttons;
}

const PadLayout* matchPadLayout(const PadButtons& buttons, const PedalSources& sources, bool steersRight) {
    const std::optional<PedalSet> set = matchPedalSet(sources, steersRight);
    for (const PadLayout& layout : padLayouts())
        if (set == layout.pedals && buttons == layout.buttons)
            return &layout;
    return nullptr;
}

const WheelButtons& defaultWheelButtons() {
    using enum PadAction;
    static const WheelButtons buttons = [] {
        const std::string g29 = "046d:c24f";
        WheelButtons out;
        for (const auto& [action, button] : Buttons{{Boost, 0},
                                                    {Aero, 1},
                                                    {MfdPage, 2},
                                                    {Camera, 3},
                                                    {ShiftUp, 4},
                                                    {ShiftDown, 5},
                                                    {Restart, 8},
                                                    {Pause, 9}})
            out[static_cast<std::size_t>(action)] = WheelButton{g29, button, -1, 0};
        for (const auto& [action, direction] : Buttons{{MfdUp, 1}, {MfdNext, 2}, {MfdDown, 4}, {MfdPrev, 8}})
            out[static_cast<std::size_t>(action)] = WheelButton{g29, -1, 0, direction};
        return out;
    }();
    return buttons;
}

const char* idOf(WheelPart part) {
    static constexpr std::array kIds{"steer", "throttle", "brake", "clutch", "handbrake"};
    return kIds[static_cast<std::size_t>(part)];
}

const std::optional<WheelAxis>& WheelAxes::pedal(WheelPart part) const {
    return part == WheelPart::Throttle ? throttle
           : part == WheelPart::Brake  ? brake
           : part == WheelPart::Clutch ? clutch
                                       : handbrake;
}

std::optional<WheelAxis>& WheelAxes::pedal(WheelPart part) {
    return const_cast<std::optional<WheelAxis>&>(std::as_const(*this).pedal(part));
}

void WheelAxes::clear(WheelPart part) {
    if (part == WheelPart::Steer)
        steer.reset();
    else
        pedal(part).reset();
}

WheelRebound rebindWheelButton(const WheelButtons& buttons, PadAction action, const WheelButton& button) {
    WheelRebound out{.buttons = buttons, .movedFrom = std::nullopt};
    const auto at = [](PadAction a) { return static_cast<std::size_t>(a); };
    if (action == PadAction::Neutral &&
        (buttons[at(PadAction::ShiftUp)] == button || buttons[at(PadAction::ShiftDown)] == button)) {
        out.gearForNeutral = true;
        return out;
    }
    for (std::size_t i = 0; i < kPadActions; i++)
        if (i != at(action) && buttons[i] == button) {
            out.buttons[i].reset();
            if (!out.movedFrom)
                out.movedFrom = static_cast<PadAction>(i);
        }
    out.buttons[at(action)] = button;
    return out;
}

} // namespace lcd
