#pragma once

// What the menus sound like (the web's useUiSound.ts): the parts say what a press did ("confirm", "tick"),
// the navigation where the focus went, and of what one gesture brings about only the strongest is heard.
// `UiSounds` in QML: `UiSounds.cue("confirm", button)`. Off until the player turns it on, and never while
// driving.

#include "audio/ui_sound_player.hpp"
#include "content/player_settings.hpp"

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace lcd {

class UiCues : public QObject {
    Q_OBJECT
    /// This program can play them (it reads their files)
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    static UiCues& instance();
    bool available() const;

    /// What a part's press did, by the web's names. `value` 0 to 1 for "tick": how far along its slider is.
    Q_INVOKABLE void cue(const QString& name, QQuickItem* from = nullptr, double value = -1.0);

    /// The focus went to another part, by the keys or a pad, or following the mouse
    void moved(QQuickItem* to, bool byMouse);
    /// Esc, Backspace or B: a step back if the focus has moved, or its part has gone, once all has been done
    void backPressed(QQuickWindow* window);

    /// Asked at each press: whether the menus are up. What comes while driving isn't heard, but the press
    /// that leaves the menus is.
    void listenWhile(std::function<bool()> menusUp) { menusUp_ = std::move(menusUp); }
    void follow(const AudioSettings& audio);
    /// Each frame
    void update();
    /// Before the program ends: the sound device goes
    void close() {
        menusUp_ = nullptr;
        player_.reset();
    }
    /// For the self-test: how many were played, and the last
    qsizetype count() const { return count_; }
    const QString& last() const { return last_; }

private:
    struct From {
        QPointer<QQuickItem> item;
    };
    UiCues();
    void add(const UiCueGatherer::Candidate& candidate, QQuickItem* from);
    bool listening() const { return !menusUp_ || menusUp_(); }
    void later();
    void flush();

    std::unique_ptr<UiSoundPlayer> player_;
    bool on_ = false;
    std::function<bool()> menusUp_;
    UiCueGatherer gatherer_;
    /// Each candidate's part, in the gatherer's order
    std::vector<From> from_;
    bool waiting_ = false;
    struct Back {
        QPointer<QQuickWindow> window;
        QPointer<QQuickItem> focus;
        bool hadFocus = false;
    };
    std::optional<Back> back_;
    qsizetype count_ = 0;
    QString last_;
};

} // namespace lcd
