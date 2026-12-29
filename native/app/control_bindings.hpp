#pragma once

#include "content/player_settings.hpp"
#include "input/axis_calibration.hpp"
#include "input/input_capture.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class QKeyEvent;

namespace lcd {

/// What each key and button does, for the settings' screens (the web's KeyboardStep, ControllerStep and
/// WheelStep), and giving an action another: the screen asks for one, and the next key, button, stick or
/// lever is it. Only the actions that this version has are shown. A wheel's rim, its pedals and a handbrake's
/// lever are calibrated (AxisCalibration), and what the wheel and the gamepad say now can be seen.
class ControlBindings : public QObject {
    Q_OBJECT
    /// The actions' ids, in the web's order
    Q_PROPERTY(QStringList keyActions READ keyActions CONSTANT)
    Q_PROPERTY(QStringList padActions READ padActions CONSTANT)
    /// Each action's keys by its id: [name], as this keyboard prints them
    Q_PROPERTY(QVariantMap keys READ keys NOTIFY changed)
    /// The key that stands for each of the in-car menu's actions in its prompts: {text, arrow}, `arrow` "up"
    /// and so on for one that is drawn
    Q_PROPERTY(QVariantMap mfdKeys READ mfdKeys NOTIFY changed)
    /// "wasd", "arrows" or "" for the player's own
    Q_PROPERTY(QString keyLayout READ keyLayout NOTIFY changed)
    /// What this keyboard prints on W, A, S and D
    Q_PROPERTY(QString driveLetters READ driveLetters NOTIFY changed)
    Q_PROPERTY(bool keysChanged READ keysChanged NOTIFY changed)

    /// Each action's button by its id, in the browser's numbers, -1 for none
    Q_PROPERTY(QVariantMap padButtons READ padButtons NOTIFY changed)
    /// [{id, label, stick, up, down}]: with the pedals on a stick, and its gears' buttons
    Q_PROPERTY(QVariantList padLayouts READ padLayouts CONSTANT)
    /// "" for the player's own
    Q_PROPERTY(QString padLayout READ padLayout NOTIFY changed)
    /// Where the pedals are, {throttle, brake, clutch}: each {axis, number, sign}, or empty
    Q_PROPERTY(QVariantMap pedals READ pedals NOTIFY changed)
    /// "triggers", "stick" or "" for the player's own
    Q_PROPERTY(QString pedalSet READ pedalSet NOTIFY changed)
    /// An action on the click of a stick that has a pedal, {button, action}, or empty
    Q_PROPERTY(QVariantMap stickClick READ stickClick NOTIFY changed)
    /// Why the right stick can't look around: "pedals", "steering" or ""
    Q_PROPERTY(QString rightStickTaken READ rightStickTaken NOTIFY changed)
    Q_PROPERTY(bool padChanged READ padChanged NOTIFY changed)
    /// The gamepad's: "xbox", "playstation" or "generic", and "" without one
    Q_PROPERTY(QString family READ family NOTIFY devicesChanged)

    /// Each action's button on a wheel or another device by its id: {button, direction, other}: `button` -1
    /// for a hat's `direction` ("up"...), `other` the name of a device that isn't the wheel; empty for none
    Q_PROPERTY(QVariantMap wheelButtons READ wheelButtons NOTIFY changed)
    Q_PROPERTY(bool wheelChanged READ wheelChanged NOTIFY changed)

    /// Where the wheel's parts are read, by "steer", "throttle", "brake", "clutch" and "handbrake": {axis,
    /// name, own}: the device's `name`, "" while it isn't plugged in, and whether the player calibrated it;
    /// or empty
    Q_PROPERTY(QVariantMap wheelAxes READ wheelAxes NOTIFY changed)
    /// Something is plugged in that could be a wheel, pedals or a lever
    Q_PROPERTY(bool axesPlugged READ axesPlugged NOTIFY devicesChanged)
    /// What is plugged in, each {name, kind, axes, buttons, drives}: `kind` is "wheel", "controller" or
    /// "other", `axes` and `buttons` how many it has, and `drives` says that it is the one that drives the
    /// car
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    /// The part being calibrated, {part, stage, all}: `stage` "rest", "act" or "locked", `all` when others
    /// follow; or empty
    Q_PROPERTY(QVariantMap calibration READ calibration NOTIFY calibrationChanged)
    /// How far that part is moved, 0 to 1
    Q_PROPERTY(double calibrationMeter READ calibrationMeter NOTIFY calibrationMeterChanged)
    /// Someone looks at `liveWheel` and `livePad`: they are kept up only then
    Q_PROPERTY(bool watched MEMBER watched_)
    /// What the wheel says now by its parts, 0 to 1, but `steer` from -1, left, and `degrees`; without what
    /// isn't there
    Q_PROPERTY(QVariantMap liveWheel READ liveWheel NOTIFY liveChanged)
    /// The same of the gamepad: {name, stick, steer, throttle, brake, clutch, throttleShaped, brakeShaped}:
    /// the steering stick as it is and as the car gets it, the pedals before and after their curves; or empty
    Q_PROPERTY(QVariantMap livePad READ livePad NOTIFY liveChanged)

    /// What waits for a press now, {kind, action, slot}: `kind` is "key", "pad", "pedal" or "wheel"; or empty
    Q_PROPERTY(QVariantMap waiting READ waiting NOTIFY waitingChanged)
    /// What came of the last press, {kind, why, ...}, or empty. `why`: "reserved" (key), "moved" (key, button
    /// or bound, and action, who had it), "pedal" (button, pedal: it works that one), "gear" (button: neutral
    /// is both gears together), "steering", "otherPedal" (pedal)
    Q_PROPERTY(QVariantMap notice READ notice NOTIFY waitingChanged)

public:
    struct Hooks {
        std::function<const PlayerSettings&()> settings;
        std::function<void(const PlayerSettings&)> change;
    };
    explicit ControlBindings(Hooks hooks);

    /// The settings changed, by whomever
    void follow() { emit changed(); }

    /// Once a frame, before the menus read the pads
    void update(const std::vector<InputDevice>& devices, double nowMs);
    /// The menus take no buttons now
    bool holdsMenus() const { return holdsMenus_; }
    /// Something is waited for: every key comes here, before anything else has it
    bool waits() const { return asked_.has_value(); }
    void takeKey(const QKeyEvent& press);
    /// A part of the wheel is being calibrated: Esc ends it, and the other keys work the buttons beside it
    bool calibrates() const { return calibration_.has_value(); }

    QStringList keyActions() const;
    QStringList padActions() const;
    QVariantMap keys() const;
    QVariantMap mfdKeys() const;
    QString keyLayout() const;
    QString driveLetters() const;
    bool keysChanged() const;
    QVariantMap padButtons() const;
    /// What a key is called
    QString nameOf(const std::string& code) const;
    QVariantList padLayouts() const;
    QString padLayout() const;
    QVariantMap pedals() const;
    QString pedalSet() const;
    QVariantMap stickClick() const;
    QString rightStickTaken() const;
    bool padChanged() const;
    QString family() const { return family_; }
    QVariantMap wheelButtons() const;
    bool wheelChanged() const;
    QVariantMap wheelAxes() const;
    bool axesPlugged() const { return axesPlugged_; }
    QVariantList devices() const { return devices_; }
    QVariantMap calibration() const;
    double calibrationMeter() const { return calibration_ ? calibration_->meter() : 0.0; }
    QVariantMap liveWheel() const { return liveWheel_; }
    QVariantMap livePad() const { return livePad_; }
    QVariantMap waiting() const;
    QVariantMap notice() const { return notice_; }

    /// Waits for what will do this action, or stops waiting for it
    Q_INVOKABLE void ask(const QString& kind, const QString& action, int slot = 0);
    /// Stops the calibration too
    Q_INVOKABLE void cancel();

    /// Begins to calibrate this part of the wheel
    /// @param all the throttle and the brake after it
    Q_INVOKABLE void calibrate(const QString& part, bool all = false);
    /// The part is let go
    Q_INVOKABLE void proceed();
    /// A pedal was pressed as far as it goes, though it wasn't let go or has a short way
    Q_INVOKABLE void saveCalibration();
    /// A known wheel's own axis again, or none
    Q_INVOKABLE void clearWheelAxis(const QString& part);
    Q_INVOKABLE void resetPedals();
    /// The steering stick's curve in this many steps from -1 to 1
    Q_INVOKABLE QVariantList stickCurve(double deadzone, double outer, double linearity, int steps) const;

    Q_INVOKABLE void clearKey(const QString& action, int slot);
    Q_INVOKABLE void chooseKeyLayout(const QString& id);
    Q_INVOKABLE void clearPadButton(const QString& action);
    Q_INVOKABLE void choosePadLayout(const QString& id);
    Q_INVOKABLE void choosePedalSet(const QString& id);
    Q_INVOKABLE void clearClutch();
    Q_INVOKABLE void clearWheelButton(const QString& action);
    Q_INVOKABLE void resetKeys();
    Q_INVOKABLE void resetPad();
    Q_INVOKABLE void resetWheel();

signals:
    void changed();
    void devicesChanged();
    void waitingChanged();
    void calibrationChanged();
    void calibrationMeterChanged();
    void liveChanged();

private:
    struct Asked {
        InputCapture::Wants wants{};
        /// Of the device's kind: a key's, a button's or a pedal's
        int action = 0;
        std::size_t slot = 0;
        /// Its capture begins with the next frame's devices
        bool begun = false;
    };
    const PlayerSettings& now() const { return hooks_.settings(); }
    bool steersRight() const { return now().pad.steerStick == "right"; }
    template <typename Edit> void edit(Edit&& change);
    QVariantMap described(const WheelButton& bound) const;
    QString otherDevice(const std::string& key) const;
    void take(const InputCapture::Caught& caught);
    /// It is done, with this to say
    void finish(const QVariantMap& notice = {});
    /// It goes on, with this to say
    void refuse(const QVariantMap& notice);
    void measure(const std::vector<InputDevice>& devices);
    void calibrated(const AxisCalibration::Result& result);
    void endCalibration();
    void watch(const std::vector<InputDevice>& devices);

    Hooks hooks_;
    std::optional<Asked> asked_;
    InputCapture capture_;
    bool holdsMenus_ = false;
    QVariantMap notice_;
    QString family_;
    /// The names of what is plugged in, but for gamepads and wheels to drive with, by what the settings call
    /// them
    std::map<std::string, QString> others_;
    double nowMs_ = 0.0;

    std::optional<AxisCalibration> calibration_;
    bool calibratesAll_ = false;
    /// The menus' Back, held in the frame before
    bool backHeld_ = true;
    bool axesPlugged_ = false;
    QVariantList devices_;
    QVariantMap wheelAxes_;
    bool watched_ = false;
    QVariantMap liveWheel_;
    QVariantMap livePad_;
};

} // namespace lcd
