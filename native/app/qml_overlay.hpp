#pragma once

#include "input/devices.hpp"
#include "render/glass.hpp"
#include "render/renderer.hpp"

#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>

#include <memory>
#include <vector>

namespace lcd {

class ForceTest;
class InputStatus;
class SceneControls;
class SoundTest;

/// The interface, written in QML. Qt draws it into the renderer's overlay, on the renderer's own device and
/// queue, and only when it has changed. It never has a window of its own.
class QmlOverlay {
public:
    /// @param window that shows it and whose events it is given
    /// @param page the QML file it shows, such as qrc:/qml/Main.qml
    /// @param properties values for the page's own properties, besides scene, input, sound and force
    /// @throws std::runtime_error with QML's messages, when it doesn't load
    QmlOverlay(QWindow& window, const Renderer& renderer, const QUrl& page, const QVariantMap& properties,
               SceneControls& scene, InputStatus& input, SoundTest& sound, ForceTest& force);
    ~QmlOverlay();
    QmlOverlay(const QmlOverlay&) = delete;
    QmlOverlay& operator=(const QmlOverlay&) = delete;

    /// Draws it, if it or the overlay's size has changed. Not while the renderer records a frame.
    void update();
    /// Lays out what changed now, before the next picture (positioners and layouts wait for it)
    void polish();
    /// Gives it one of the window's events
    /// @returns whether something in it took the event
    bool deliver(QEvent* event);
    /// The pads' menu buttons, each frame
    void menuPads(const std::vector<InputDevice>& devices, double nowMs);

    /// For keyboards that compose text
    QObject* focusObject() const { return quick_->focusObject(); }
    /// Its panes of glass when it was last drawn, in the window's pixels
    const std::vector<GlassPane>& glass() const { return glass_; }
    QQuickItem* root() const { return root_.get(); }
    /// How many times it was drawn, and how long this thread took for the slowest
    int timesDrawn() const { return timesDrawn_; }
    double worstMs() const { return worstMs_; }

private:
    /// Tells Qt which window the interface is really seen in
    class Control : public QQuickRenderControl {
    public:
        explicit Control(QWindow& window) : window_(window) {}
        QWindow* renderWindow(QPoint* offset) override {
            if (offset != nullptr)
                *offset = {};
            return &window_;
        }

    private:
        QWindow& window_;
    };

    QWindow& window_;
    const Renderer& renderer_;
    std::unique_ptr<QQmlEngine> engine_;
    std::unique_ptr<Control> control_;
    std::unique_ptr<QQuickWindow> quick_;
    std::unique_ptr<QQuickItem> root_;
    std::vector<GlassPane> glass_;
    unsigned version_ = 0;
    bool changed_ = true;
    int timesDrawn_ = 0;
    double worstMs_ = 0.0;
};

} // namespace lcd
