#include "app/control_bindings.hpp"

#include "app/key_codes.hpp"
#include "input/controls.hpp"
#include "input/menu_pad.hpp"
#include "input/mfd.hpp"

#include <QKeyEvent>

#include <algorithm>
#include <array>
#include <utility>

namespace lcd {

namespace {

/// The actions that something here answers to. The others keep their keys and buttons for the version that
/// has them.
constexpr std::array kKeys{
    KeyAction::Throttle,     KeyAction::Brake,      KeyAction::SteerLeft,      KeyAction::SteerRight,
    KeyAction::ShiftUp,      KeyAction::ShiftDown,  KeyAction::Neutral,        KeyAction::Camera,
    KeyAction::RacingLine,   KeyAction::Mute,       KeyAction::Autopilot,      KeyAction::Restart,
    KeyAction::ThrottleHalf, KeyAction::BrakeHalf,  KeyAction::Clutch,         KeyAction::Handbrake,
    KeyAction::Hud,          KeyAction::Headlights, KeyAction::HeadlightFlash, KeyAction::MfdPage,
    KeyAction::Mfd,          KeyAction::MfdUp,      KeyAction::MfdDown,        KeyAction::MfdPrev,
    KeyAction::MfdNext,      KeyAction::ExtraA,     KeyAction::ExtraB,         KeyAction::MpsPresetCycle,
    KeyAction::MpsPreset1,   KeyAction::MpsPreset2, KeyAction::MpsPreset3,     KeyAction::MpsPreset4,
    KeyAction::PitLimiter,   KeyAction::TowToPit,   KeyAction::Usage,          KeyAction::Odometer};
constexpr std::array kButtons{
    PadAction::ShiftUp,    PadAction::ShiftDown,  PadAction::Neutral,        PadAction::Handbrake,
    PadAction::Camera,     PadAction::RacingLine, PadAction::Restart,        PadAction::Pause,
    PadAction::Hud,        PadAction::Headlights, PadAction::HeadlightFlash, PadAction::Mfd,
    PadAction::MfdPage,    PadAction::MfdUp,      PadAction::MfdDown,        PadAction::MfdPrev,
    PadAction::MfdNext,    PadAction::ExtraA,     PadAction::ExtraB,         PadAction::MpsPresetCycle,
    PadAction::MpsPreset1, PadAction::MpsPreset2, PadAction::MpsPreset3,     PadAction::MpsPreset4,
    PadAction::PitLimiter, PadAction::TowToPit};
constexpr std::array kPedalIds{"throttle", "brake", "clutch"};

bool shown(KeyAction action) {
    return std::ranges::find(kKeys, action) != kKeys.end();
}
bool shown(PadAction action) {
    return std::ranges::find(kButtons, action) != kButtons.end();
}

const char* pedalId(PadPedal pedal) {
    return kPedalIds[static_cast<std::size_t>(pedal)];
}

const char* kindId(InputCapture::Wants wants) {
    switch (wants) {
    case InputCapture::Wants::Key:
        return "key";
    case InputCapture::Wants::PadButton:
        return "pad";
    case InputCapture::Wants::PadPedal:
        return "pedal";
    case InputCapture::Wants::DeviceButton:
        return "wheel";
    case InputCapture::Wants::Lever:
        return "lever";
    }
    return "";
}

} // namespace

ControlBindings::ControlBindings(Hooks hooks) : hooks_(std::move(hooks)) {}

template <typename Edit> void ControlBindings::edit(Edit&& change) {
    PlayerSettings next = now();
    change(next);
    hooks_.change(next);
}

// ---- What there is ----

QStringList ControlBindings::keyActions() const {
    QStringList out;
    for (const KeyAction action : kKeys)
        out.append(QString::fromLatin1(idOf(action)));
    return out;
}

QStringList ControlBindings::padActions() const {
    QStringList out;
    for (const PadAction action : kButtons)
        out.append(QString::fromLatin1(idOf(action)));
    return out;
}

QString ControlBindings::nameOf(const std::string& code) const {
    // The arrows by name: a sign alone says little in a sentence
    for (const auto& [arrow, name] :
         {std::pair{"ArrowUp", "Up"}, {"ArrowDown", "Down"}, {"ArrowLeft", "Left"}, {"ArrowRight", "Right"}})
        if (code == arrow)
            return QString::fromLatin1(name);
    const auto printed = now().keyNames.find(code);
    return QString::fromStdString(keyLabel(code, printed != now().keyNames.end() ? printed->second : ""));
}

QVariantMap ControlBindings::keys() const {
    QVariantMap out;
    for (const KeyAction action : kKeys) {
        QVariantList names;
        for (const std::string& code : keysOf(now().keys, action))
            names.append(nameOf(code));
        out.insert(QString::fromLatin1(idOf(action)), names);
    }
    return out;
}

QVariantMap ControlBindings::mfdKeys() const {
    // Not on every keyboard: another of the action's keys is shown before these
    static constexpr std::array<std::string_view, 6> kAside{"Insert", "Delete", "Home",
                                                            "End",    "PageUp", "PageDown"};
    QVariantMap out;
    for (const KeyAction action : {KeyAction::MfdUp, KeyAction::MfdDown, KeyAction::MfdPrev,
                                   KeyAction::MfdNext, KeyAction::MfdPage, KeyAction::Mfd}) {
        const std::vector<std::string>& codes = keysOf(now().keys, action);
        if (codes.empty())
            continue;
        const auto near = std::ranges::find_if(
            codes, [](const std::string& code) { return std::ranges::find(kAside, code) == kAside.end(); });
        const std::string& code = near != codes.end() ? *near : codes.front();
        const std::string typed = originalDialLabel(action, code);
        const bool arrow = code.starts_with("Arrow");
        out.insert(QString::fromLatin1(idOf(action)),
                   QVariantMap{{"text", typed.empty() ? nameOf(code) : QString::fromStdString(typed)},
                               {"arrow", arrow ? nameOf(code).toLower() : QString()}});
    }
    return out;
}

QString ControlBindings::keyLayout() const {
    const auto layout = matchKeyLayout(now().keys);
    return !layout                      ? QString()
           : *layout == KeyLayout::Wasd ? QStringLiteral("wasd")
                                        : QStringLiteral("arrows");
}

QString ControlBindings::driveLetters() const {
    return nameOf("KeyW") + nameOf("KeyA") + nameOf("KeyS") + nameOf("KeyD");
}

bool ControlBindings::keysChanged() const {
    return now().keys != lcd::keyLayout(KeyLayout::Wasd);
}

QVariantMap ControlBindings::padButtons() const {
    QVariantMap out;
    for (const PadAction action : kButtons)
        out.insert(QString::fromLatin1(idOf(action)), buttonOf(now().padButtons, action).value_or(-1));
    return out;
}

QVariantList ControlBindings::padLayouts() const {
    QVariantList out;
    for (const PadLayout& layout : lcd::padLayouts())
        out.append(QVariantMap{{"id", QString::fromLatin1(layout.id)},
                               {"label", QString::fromUtf8(layout.label)},
                               {"stick", layout.pedals == PedalSet::Stick},
                               {"up", buttonOf(layout.buttons, PadAction::ShiftUp).value_or(-1)},
                               {"down", buttonOf(layout.buttons, PadAction::ShiftDown).value_or(-1)}});
    return out;
}

QString ControlBindings::padLayout() const {
    const PadLayout* layout = matchPadLayout(now().padButtons, now().pad.pedals, steersRight());
    return layout != nullptr ? QString::fromLatin1(layout->id) : QString();
}

QVariantMap ControlBindings::pedals() const {
    QVariantMap out;
    for (const PadPedal pedal : {PadPedal::Throttle, PadPedal::Brake, PadPedal::Clutch}) {
        QVariantMap one;
        if (const auto& at = now().pad.pedals.of(pedal))
            one = {{"axis", at->axis}, {"number", at->number}, {"sign", at->sign}};
        out.insert(QString::fromLatin1(pedalId(pedal)), one);
    }
    return out;
}

QString ControlBindings::pedalSet() const {
    const auto set = matchPedalSet(now().pad.pedals, steersRight());
    return !set ? QString() : *set == PedalSet::Stick ? QStringLiteral("stick") : QStringLiteral("triggers");
}

QVariantMap ControlBindings::stickClick() const {
    for (const int click : pedalStickClicks(now().pad.pedals))
        for (const PadAction action : kButtons)
            if (buttonOf(now().padButtons, action) == click)
                return {{"button", click}, {"action", QString::fromLatin1(idOf(action))}};
    return {};
}

QString ControlBindings::rightStickTaken() const {
    return steersRight()                         ? QStringLiteral("steering")
           : pedalOnRightStick(now().pad.pedals) ? QStringLiteral("pedals")
                                                 : QString();
}

bool ControlBindings::padChanged() const {
    return now().padButtons != defaultPadButtons() ||
           now().pad.pedals != lcd::pedalSet(PedalSet::Stick, steersRight());
}

QString ControlBindings::otherDevice(const std::string& key) const {
    const auto known = others_.find(key);
    return known != others_.end() ? known->second : QString();
}

QVariantMap ControlBindings::described(const WheelButton& bound) const {
    const char* direction = bound.button >= 0      ? ""
                            : bound.direction == 1 ? "up"
                            : bound.direction == 2 ? "right"
                            : bound.direction == 4 ? "down"
                                                   : "left";
    return {{"button", bound.button},
            {"direction", QString::fromLatin1(direction)},
            {"other", otherDevice(bound.device)}};
}

QVariantMap ControlBindings::wheelButtons() const {
    QVariantMap out;
    for (const PadAction action : kButtons) {
        const auto& bound = now().wheel.buttons[static_cast<std::size_t>(action)];
        out.insert(QString::fromLatin1(idOf(action)), bound ? described(*bound) : QVariantMap{});
    }
    return out;
}

QVariantMap ControlBindings::lever() const {
    const auto& lever = now().wheel.handbrake;
    return lever ? QVariantMap{{"axis", lever->axis}, {"other", otherDevice(lever->device)}} : QVariantMap{};
}

bool ControlBindings::wheelChanged() const {
    return now().wheel.buttons != defaultWheelButtons() || now().wheel.handbrake.has_value();
}

QVariantMap ControlBindings::waiting() const {
    if (!asked_)
        return {};
    QString action;
    switch (asked_->wants) {
    case InputCapture::Wants::Key:
        action = QString::fromLatin1(idOf(static_cast<KeyAction>(asked_->action)));
        break;
    case InputCapture::Wants::PadPedal:
        action = QString::fromLatin1(pedalId(static_cast<PadPedal>(asked_->action)));
        break;
    case InputCapture::Wants::PadButton:
    case InputCapture::Wants::DeviceButton:
        action = QString::fromLatin1(idOf(static_cast<PadAction>(asked_->action)));
        break;
    case InputCapture::Wants::Lever:
        break;
    }
    return {{"kind", QString::fromLatin1(kindId(asked_->wants))},
            {"action", action},
            {"slot", static_cast<int>(asked_->slot)}};
}

// ---- Waiting for one ----

void ControlBindings::ask(const QString& kind, const QString& action, int slot) {
    Asked next;
    const std::string id = action.toStdString();
    if (kind == "key") {
        const auto key = keyActionOf(id);
        if (!key || slot < 0)
            return;
        next.wants = InputCapture::Wants::Key;
        next.action = static_cast<int>(*key);
        // The next free one
        next.slot = std::min(static_cast<std::size_t>(slot), keysOf(now().keys, *key).size());
    } else if (kind == "pedal") {
        const auto pedal = std::ranges::find(kPedalIds, id);
        if (pedal == kPedalIds.end())
            return;
        next.wants = InputCapture::Wants::PadPedal;
        next.action = static_cast<int>(pedal - kPedalIds.begin());
    } else if (kind == "pad" || kind == "wheel") {
        const auto button = padActionOf(id);
        if (!button)
            return;
        next.wants = kind == "pad" ? InputCapture::Wants::PadButton : InputCapture::Wants::DeviceButton;
        next.action = static_cast<int>(*button);
    } else if (kind == "lever") {
        next.wants = InputCapture::Wants::Lever;
    } else {
        return;
    }
    // The same one again: never mind
    if (asked_ && asked_->wants == next.wants && asked_->action == next.action && asked_->slot == next.slot) {
        cancel();
        return;
    }
    asked_ = next;
    holdsMenus_ = true;
    notice_.clear();
    emit waitingChanged();
}

void ControlBindings::cancel() {
    if (!asked_)
        return;
    finish();
}

void ControlBindings::finish(const QVariantMap& notice) {
    asked_.reset();
    capture_.stop(nowMs_);
    notice_ = notice;
    emit waitingChanged();
}

void ControlBindings::refuse(const QVariantMap& notice) {
    notice_ = notice;
    emit waitingChanged();
}

void ControlBindings::update(const std::vector<InputDevice>& devices, double nowMs) {
    nowMs_ = nowMs;
    QString family;
    std::map<std::string, QString> others;
    for (const InputDevice& device : devices) {
        if (isPad(device)) {
            if (family.isEmpty()) {
                const PadFamily of = padFamilyOf(device);
                family = of == PadFamily::PlayStation ? QStringLiteral("playstation")
                         : of == PadFamily::Xbox      ? QStringLiteral("xbox")
                                                      : QStringLiteral("generic");
            }
        } else if (!drivesWheel(device, 0)) {
            others.try_emplace(deviceKey(device), QString::fromStdString(device.name));
        }
    }
    if (family != family_ || others != others_) {
        family_ = family;
        others_ = std::move(others);
        emit devicesChanged();
        emit changed();
    }
    if (asked_) {
        if (!asked_->begun) {
            asked_->begun = true;
            capture_.start(asked_->wants, devices, nowMs);
        }
        take(capture_.update(devices, nowMs));
        // Nothing came
        if (asked_ && !capture_.running())
            finish();
    }
    holdsMenus_ = capture_.holdsMenus(devices, nowMs);
}

void ControlBindings::takeKey(const QKeyEvent& press) {
    if (!asked_)
        return;
    // The key that chose the slot, still held
    if (press.isAutoRepeat())
        return;
    const std::string code = keyCodeOf(press);
    if (code == "Escape") {
        cancel();
        return;
    }
    if (asked_->wants != InputCapture::Wants::Key || code.empty())
        return;
    if (isReservedKey(code)) {
        refuse({{"kind", "key"}, {"why", "reserved"}, {"key", nameOf(code)}});
        return;
    }
    const auto action = static_cast<KeyAction>(asked_->action);
    QVariantMap said;
    for (std::size_t i = 0; i < kKeyActions && said.isEmpty(); i++) {
        const auto owner = static_cast<KeyAction>(i);
        if (owner != action && shown(owner) && std::ranges::find(now().keys[i], code) != now().keys[i].end())
            said = {{"kind", "key"},
                    {"why", "moved"},
                    {"key", nameOf(code)},
                    {"action", QString::fromLatin1(idOf(owner))}};
    }
    const std::size_t slot = asked_->slot;
    edit([&](PlayerSettings& next) { next.keys = rebindKey(next.keys, action, slot, code); });
    finish(said);
}

void ControlBindings::take(const InputCapture::Caught& caught) {
    if (!asked_)
        return;
    if (caught.padButton) {
        const int button = *caught.padButton;
        const auto action = static_cast<PadAction>(asked_->action);
        if (const auto pedal = pedalOnButton(now().pad.pedals, button)) {
            refuse({{"kind", "pad"},
                    {"why", "pedal"},
                    {"button", button},
                    {"pedal", QString::fromLatin1(pedalId(*pedal))}});
            return;
        }
        if (action == PadAction::Neutral && (buttonOf(now().padButtons, PadAction::ShiftUp) == button ||
                                             buttonOf(now().padButtons, PadAction::ShiftDown) == button)) {
            refuse({{"kind", "pad"}, {"why", "gear"}, {"button", button}});
            return;
        }
        QVariantMap said;
        for (const PadAction owner : kButtons)
            if (owner != action && buttonOf(now().padButtons, owner) == button)
                said = {{"kind", "pad"},
                        {"why", "moved"},
                        {"button", button},
                        {"action", QString::fromLatin1(idOf(owner))}};
        edit([&](PlayerSettings& next) {
            next.padButtons = rebindPadButton(next.padButtons, action, button);
        });
        finish(said);
    } else if (caught.pedal) {
        const PedalRebound done =
            rebindPedal(now().pad.pedals, now().padButtons, static_cast<PadPedal>(asked_->action),
                        *caught.pedal, steersRight());
        if (done.refused == PedalRebound::Refused::SteeringStick) {
            refuse({{"kind", "pedal"}, {"why", "steering"}});
            return;
        }
        if (done.refused == PedalRebound::Refused::OtherPedal) {
            refuse({{"kind", "pedal"},
                    {"why", "otherPedal"},
                    {"pedal", QString::fromLatin1(pedalId(done.other))}});
            return;
        }
        edit([&](PlayerSettings& next) {
            next.pad.pedals = done.sources;
            next.padButtons = done.buttons;
        });
        finish();
    } else if (caught.button) {
        const auto action = static_cast<PadAction>(asked_->action);
        const WheelRebound done = rebindWheelButton(now().wheel.buttons, action, *caught.button);
        if (done.gearForNeutral) {
            refuse({{"kind", "wheel"}, {"why", "gear"}});
            return;
        }
        QVariantMap said;
        if (done.movedFrom && shown(*done.movedFrom))
            said = {{"kind", "wheel"},
                    {"why", "moved"},
                    {"bound", described(*caught.button)},
                    {"action", QString::fromLatin1(idOf(*done.movedFrom))}};
        edit([&](PlayerSettings& next) { next.wheel.buttons = done.buttons; });
        finish(said);
    } else if (caught.lever) {
        edit([&](PlayerSettings& next) { next.wheel.handbrake = caught.lever; });
        finish();
    }
}

// ---- Without waiting ----

void ControlBindings::clearKey(const QString& action, int slot) {
    if (const auto key = keyActionOf(action.toStdString()); key && slot >= 0)
        edit([&](PlayerSettings& next) {
            next.keys = lcd::clearKey(next.keys, *key, static_cast<std::size_t>(slot));
        });
}

void ControlBindings::chooseKeyLayout(const QString& id) {
    edit([&](PlayerSettings& next) {
        next.keys = lcd::keyLayout(id == "arrows" ? KeyLayout::Arrows : KeyLayout::Wasd);
    });
}

void ControlBindings::clearPadButton(const QString& action) {
    if (const auto button = padActionOf(action.toStdString()))
        edit([&](PlayerSettings& next) { next.padButtons = lcd::clearPadButton(next.padButtons, *button); });
}

void ControlBindings::choosePadLayout(const QString& id) {
    for (const PadLayout& layout : lcd::padLayouts())
        if (id == QLatin1String(layout.id))
            edit([&](PlayerSettings& next) {
                next.pad.pedals = withPedalSet(next.pad.pedals, layout.pedals, steersRight());
                // A clutch on one of its buttons keeps it
                next.padButtons = freePedalButtons(layout.buttons, next.pad.pedals);
            });
}

void ControlBindings::choosePedalSet(const QString& id) {
    edit([&](PlayerSettings& next) {
        next.pad.pedals = withPedalSet(next.pad.pedals, id == "stick" ? PedalSet::Stick : PedalSet::Triggers,
                                       steersRight());
        next.padButtons = freePedalButtons(next.padButtons, next.pad.pedals);
    });
}

void ControlBindings::clearClutch() {
    edit([](PlayerSettings& next) { next.pad.pedals.clutch.reset(); });
}

void ControlBindings::clearWheelButton(const QString& action) {
    if (const auto button = padActionOf(action.toStdString()))
        edit([&](PlayerSettings& next) { next.wheel.buttons[static_cast<std::size_t>(*button)].reset(); });
}

void ControlBindings::clearLever() {
    edit([](PlayerSettings& next) { next.wheel.handbrake.reset(); });
}

void ControlBindings::resetKeys() {
    chooseKeyLayout(QStringLiteral("wasd"));
}

void ControlBindings::resetPad() {
    edit([&](PlayerSettings& next) {
        next.pad.pedals = lcd::pedalSet(PedalSet::Stick, steersRight());
        next.padButtons = defaultPadButtons();
    });
}

void ControlBindings::resetWheel() {
    edit([](PlayerSettings& next) {
        next.wheel.buttons = defaultWheelButtons();
        next.wheel.handbrake.reset();
    });
}

} // namespace lcd
