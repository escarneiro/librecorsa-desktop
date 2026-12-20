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

protected:
    void exposeEvent(QExposeEvent* event) override;
    bool event(QEvent* event) override;

private:
    void drawFrame();
    /// @returns whether a frame was shown
    bool tryDrawFrame();
    /// Draws again when it is time to
    void scheduleFrame();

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
};

} // namespace lcd
