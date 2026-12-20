#pragma once

#include "app/force_test.hpp"
#include "app/frame_limiter.hpp"
#include "app/input_status.hpp"
#include "app/qml_overlay.hpp"
#include "app/scene_controls.hpp"
#include "app/sound_test.hpp"
#include "render/renderer.hpp"

#include <QTimer>
#include <QWindow>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lcd {

/// The game's window. Qt owns it and its events, our renderer draws all of it, and the interface lies over
/// the scene.
class RenderWindow : public QWindow {
public:
    /// @param car, track what to show: the car at the circuit's start
    /// @param recording a drive to play there, as in SceneControls
    /// @param bodyDrop as in CarRig
    /// @param data as in SceneControls
    RenderWindow(QVulkanInstance& instance, Model car, double bodyDrop, Track track,
                 std::filesystem::path recording, std::optional<CarData> data);
    ~RenderWindow() override;

    /// After each frame shown
    std::function<void()> onFrame;
    /// Drawing failed for good. No more frames follow.
    std::function<void(const QString&)> onError;

    /// The QML page it shows over the scene, and values for its properties; the game's own unless changed
    /// before the first frame
    void setPage(const QUrl& page, const QVariantMap& properties) {
        page_ = page;
        pageProperties_ = properties;
    }

    SceneControls& scene() { return scene_; }
    SoundTest& sound() { return sound_; }
    /// Nullptr until the first frame
    const Renderer* renderer() const { return renderer_.get(); }
    const QmlOverlay* overlay() const { return overlay_.get(); }
    QmlOverlay* overlay() { return overlay_.get(); }

    QObject* focusObject() const override;

    /// Shows the window as the settings keep it (windowed or fullscreen), or as `fullscreen` says for this run only
    void showAsKept(std::optional<bool> fullscreen);
    /// Windowed or fullscreen, the other way round, and kept so (F11 or Alt+Enter, anywhere)
    void switchWindowMode();
    /// Asked for (the platform may not be there yet)
    bool fullscreenWanted() const { return wantFullscreen_; }

protected:
    void exposeEvent(QExposeEvent* event) override;
    bool event(QEvent* event) override;

private:
    void drawFrame();
    /// @returns whether a frame was shown
    bool tryDrawFrame();
    /// Draws again when it is time to
    void scheduleFrame();
    /// Asks the platform for the mode, keeping the windowed size and maximised state to go back to
    void applyWindowMode(bool fullscreen);
    /// The settings' window mode changed (the Settings screen): the window follows
    void followSettings();
    /// The window is now fullscreen or not by the player's say (the keys, or the desktop's own controls): kept
    void keepWindowMode(bool fullscreen);
    void windowStateChanged();

    QUrl page_{QStringLiteral("qrc:/qml/Main.qml")};
    QVariantMap pageProperties_;
    Model car_;
    CarRig rig_;
    Track track_;
    Model scenery_;
    SceneControls scene_;
    InputStatus input_;
    SoundTest sound_;
    /// After the input: it uses its devices
    ForceTest force_{input_};
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<QmlOverlay> overlay_;
    FrameLimiter limiter_;
    QTimer nextFrame_;
    bool failed_ = false;
    /// The mode the window is meant to be in, and whether the platform has shown it so since it was asked for: a
    /// change from it after that is the desktop's (its own fullscreen control), one before is the platform catching up
    bool wantFullscreen_ = false;
    bool reached_ = false;
    /// The settings' window mode last followed, so that another setting's change doesn't undo `--windowed`
    std::string keptMode_;
    Qt::WindowStates windowedStates_ = Qt::WindowNoState;
    /// Started fullscreen: the size it was given, for its first time in a window (the desktop has none to go back to)
    QSize firstWindowedSize_;
};

} // namespace lcd
