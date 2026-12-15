#pragma once

#include "render/renderer.hpp"

#include <QWindow>

#include <functional>
#include <memory>

namespace lcd {

/// The game's window: Qt owns it and its events, and our renderer draws all of it
class RenderWindow : public QWindow {
public:
    explicit RenderWindow(QVulkanInstance& instance);
    ~RenderWindow() override;

    /// After each frame shown
    std::function<void()> onFrame;
    /// Drawing failed for good. No more frames follow.
    std::function<void(const QString&)> onError;

    /// Nullptr while the window has no surface
    const Renderer* renderer() const { return renderer_.get(); }

protected:
    void exposeEvent(QExposeEvent* event) override;
    bool event(QEvent* event) override;

private:
    void drawFrame();

    std::unique_ptr<Renderer> renderer_;
    bool failed_ = false;
};

} // namespace lcd
