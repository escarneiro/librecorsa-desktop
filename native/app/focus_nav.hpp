#pragma once

// The menus' one focus for the mouse, the keys and a gamepad (the web's useFocusNav and input-mode.ts, and
// docs/DESIGN.md §7). Arrows, the D-pad and the left stick move the focus to the nearest part that way, Enter or A
// presses it, Esc or B goes back one level, Q / E or LB / RB switch tabs, Menu is the screen's main action. The
// pointer focuses what it really moves onto. Parts that move by themselves (a slider's left and right, a tab strip)
// take their keys first; what they leave comes here.
//
// In QML: `FocusNav { root: page; onBack: ... }` on a screen, marks on its parts (`Nav.zone`, `Nav.entry`,
// `Nav.skip`, `Nav.row`), and the `Navigation` singleton for the input in use and the prompts.

#include "input/menu_pad.hpp"

#include <QJSValue>
#include <QObject>
#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickItem>
#include <QRectF>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <map>
#include <optional>
#include <vector>

class QKeyEvent;
class QQuickWindow;

namespace lcd {

/// A part's marks for the navigation (the web's data-nav-* attributes)
class NavAttached : public QObject {
    Q_OBJECT
    /// A group the focus comes back to where it left it (data-nav-zone)
    Q_PROPERTY(QString zone MEMBER zone NOTIFY changed)
    /// Where its zone or screen starts (data-nav-default)
    Q_PROPERTY(bool entry MEMBER entry NOTIFY changed)
    /// Passed by the arrows; Tab still stops on it (data-nav-skip)
    Q_PROPERTY(bool skip MEMBER skip NOTIFY changed)
    /// A setting row: its one control is seen as the whole row (data-setting-row)
    Q_PROPERTY(bool row MEMBER row NOTIFY changed)
    /// A row's reset button, pressed by Delete or X (data-row-reset)
    Q_PROPERTY(bool rowReset MEMBER rowReset NOTIFY changed)
    /// The pointer focuses it by moving onto it. Not tabs and lists, which would switch their page under it.
    Q_PROPERTY(bool hover MEMBER hover NOTIFY changed)
    /// A drop-down: the pointer doesn't take the focus from it
    Q_PROPERTY(bool picker MEMBER picker NOTIFY changed)
    /// Chosen in its group, where a zone starts when nothing else says (aria-checked and the like)
    Q_PROPERTY(bool chosen MEMBER chosen NOTIFY changed)

public:
    using QObject::QObject;

    QString zone;
    bool entry = false;
    bool skip = false;
    bool row = false;
    bool rowReset = false;
    bool hover = true;
    bool picker = false;
    bool chosen = false;

signals:
    void changed();
};

/// Only for its attached properties: `Nav.zone: "rail"`
class Nav : public QObject {
    Q_OBJECT
    QML_ATTACHED(NavAttached)

public:
    static NavAttached* qmlAttachedProperties(QObject* object) { return new NavAttached(object); }
};

/// nearestBox (input/menu_pad.hpp) on Qt's rectangles
int nearestBox(const QRectF& from, const std::vector<QRectF>& boxes, NavDir dir);

/// One screen's navigation. Only the newest enabled one takes input: a screen opened over another must not have
/// one press drive both.
class FocusNav : public QObject, public QQmlParserStatus {
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QQuickItem* root READ root WRITE setRoot NOTIFY rootChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    /// Esc goes back (off where something else owns Esc); B and Backspace always do
    Q_PROPERTY(bool keyboardBack MEMBER keyboardBack_ NOTIFY optionsChanged)
    /// Focuses the screen's entry when it opens
    Q_PROPERTY(bool autoFocus MEMBER autoFocus_ NOTIFY optionsChanged)
    /// Delete and X put the focused row back to its default (Settings only)
    Q_PROPERTY(bool rowReset MEMBER rowReset_ NOTIFY optionsChanged)
    /// Asked first on each arrow or pad direction, with "up", "down", "left" or "right": true when it moved the
    /// focus itself (the web's useMoveHandler)
    Q_PROPERTY(QJSValue moveHandler READ moveHandler WRITE setMoveHandler NOTIFY optionsChanged)

public:
    explicit FocusNav(QObject* parent = nullptr);
    ~FocusNav() override;

    QQuickItem* root() const { return root_; }
    void setRoot(QQuickItem* root);
    bool enabled() const { return enabled_; }
    void setEnabled(bool enabled);
    QJSValue moveHandler() const { return moveHandler_; }
    void setMoveHandler(const QJSValue& handler) {
        moveHandler_ = handler;
        emit optionsChanged();
    }

    void classBegin() override {}
    void componentComplete() override;

    /// Moves the focus into a zone, where it was left there or at its entry
    Q_INVOKABLE bool focusZone(const QString& name);
    Q_INVOKABLE bool focusInZone(const QString& name) const;
    /// Some part of the zone lies wholly above the focused one (2 px of overlap allowed)
    Q_INVOKABLE bool partsAbove(const QString& name) const;
    /// A key that reached a popup's content untaken (a popup keeps every key that bubbles up to it): handled as
    /// any key no part took. `Keys.onPressed: e => e.accepted = nav.takeKey(e.key, e.modifiers, e.isAutoRepeat)`
    Q_INVOKABLE bool takeKey(int code, int modifiers, bool autoRepeat);
    /// What an arrow does that no part took: "up", "down", "left" or "right"
    Q_INVOKABLE bool move(const QString& dir);

    /// The screen on top, or none
    static FocusNav* top();

    /// A key no part took. `fromPad` for the pad's own presses, sent as keys.
    /// @returns whether it did something with it
    bool key(QKeyEvent* event, bool fromPad);
    /// A pad's press that isn't sent as a key
    void padPress(MenuButton button);
    /// Notes where the focus went, for the zones it is in
    void remember(QQuickItem* item);
    /// The part holding the focus, or none
    QQuickItem* active() const;
    /// Whether the focus is in a text field, where the pad's arrows move on instead of moving the caret
    bool typing() const;
    /// Leaves a text field for the next part (else the one before)
    void leaveTextField();
    /// Focuses what the pointer moved onto at this point of the window
    void hover(QPointF scenePoint);

signals:
    void rootChanged();
    void enabledChanged();
    void optionsChanged();
    /// Esc, B or Backspace, one level
    void back();
    /// Menu / Start: the screen's main action
    void start();
    /// X on a pad, where no row resets (the browsers' star)
    void secondary();
    /// Q / LB
    void previousTab();
    /// E / RB
    void nextTab();
    /// Y: the screen's one extra action
    void alt();
    /// Z / C, Page Up / Page Down, LT / RT: -1 or 1
    void pageTurned(int step);

private:
    void join();
    void leave();
    bool owns() const { return top() == this; }
    bool move(NavDir dir);
    bool goBack();
    void press();
    bool resetRow();
    bool connected(void (FocusNav::*signal)()) const;
    QQuickItem* entryOf(QQuickItem* zone) const;
    QQuickItem* landingFor(QQuickItem* target, QQuickItem* from) const;
    QQuickItem* zoneNamed(const QString& name) const;
    void scrollPast(QQuickItem* from, NavDir dir);

    QPointer<QQuickItem> root_;
    bool enabled_ = true;
    bool complete_ = false;
    bool keyboardBack_ = true;
    bool autoFocus_ = true;
    bool rowReset_ = false;
    QJSValue moveHandler_;
    /// The part focused last in each zone, and in the root
    std::map<QQuickItem*, std::pair<QPointer<QQuickItem>, QPointer<QQuickItem>>> lastIn_;
    /// The part the pointer is on
    QPointer<QQuickItem> hovered_;
};

/// The input used last, for the prompts and the cursor's look, and the menus' input from the window and pads.
/// `Navigation` in QML.
class Navigation : public QObject {
    Q_OBJECT
    /// "keyboard", "pointer" or "pad"
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    /// The pad's button names: "xbox", "playstation" or "generic"
    Q_PROPERTY(QString family READ family NOTIFY modeChanged)
    /// What the prompts show: "keyboard" (also for the pointer) or the pad's family
    Q_PROPERTY(QString prompts READ prompts NOTIFY modeChanged)
    /// The focus is shown where only the keys or a pad show it (focus-visible)
    Q_PROPERTY(bool focusShown READ focusShown NOTIFY modeChanged)
    /// With a pad, the focused part has a halo too
    Q_PROPERTY(bool pad READ pad NOTIFY modeChanged)

public:
    static Navigation& instance();
    /// A pad's press is being sent as a key now
    bool sendingPad() const { return sendingPad_; }

    QString mode() const;
    QString family() const;
    QString prompts() const { return mode_ == Mode::Pad ? family() : QStringLiteral("keyboard"); }
    bool focusShown() const { return mode_ != Mode::Pointer; }
    bool pad() const { return mode_ == Mode::Pad; }

    /// Moves the focus into a zone of the screen `from` is on
    Q_INVOKABLE bool focusZone(QQuickItem* from, const QString& name);
    /// Moves the focus onto the first part inside `box` (a Disclosure's revealed rows)
    Q_INVOKABLE bool focusFirst(QQuickItem* box);
    /// The nearest of `boxes` ({x, y, width, height} in one item's coordinates) from `from` that way, or -1
    Q_INVOKABLE int nearest(const QRectF& from, const QVariantList& boxes, const QString& dir) const;

    /// The window the menus are in: its focus is followed for the zones
    void attach(QQuickWindow& window);
    /// One of the window's events, before the interface has it: notes the input in use
    void before(const QEvent& event);
    /// The same event after the interface had it. `taken` whether a part took it.
    /// @returns whether the navigation took it
    bool after(QEvent& event, bool taken);
    /// The buttons are for something else for now: a control being chosen in the settings
    void hold(bool held) { held_ = held; }
    /// The pads, each frame. `send` gives the interface a key and says whether a part took it.
    void pads(const std::vector<InputDevice>& devices, double nowMs, const std::function<bool(QKeyEvent&)>& send);

signals:
    void modeChanged();

private:
    enum class Mode { Keyboard, Pointer, Pad };
    Navigation() = default;
    void set(Mode mode, PadFamily family);
    void padPress(const MenuPress& press, const std::function<bool(QKeyEvent&)>& send);
    /// For the menus' sounds: the focus went somewhere
    void focusMoved();
    /// The part under the pointer is one that can't be used now
    bool onDisabledPart(QPointF scenePoint) const;
    bool held_ = false;
    bool sendingPad_ = false;

    Mode mode_ = Mode::Pointer;
    PadFamily family_ = PadFamily::Xbox;
    QPointF lastPointer_{-1, -1};
    QPointF lastMove_{-1, -1};
    MenuPadReader reader_;
    QPointer<QQuickWindow> window_;
    /// The part that had the focus last
    QPointer<QQuickItem> lastPart_;
    /// When an arrow, Tab or the pad's directions, and any key, were last pressed (ms), and the pointer's own
    /// move of the focus going on now
    double directionAt_ = -1e9;
    double keyAt_ = -1e9;
    bool hovering_ = false;
};

/// The window's part with the focus, for the navigation
QQuickItem* activeFocusItem();

} // namespace lcd
