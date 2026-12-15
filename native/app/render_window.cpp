#include "app/render_window.hpp"

#include <QPlatformSurfaceEvent>
#include <QVulkanInstance>

#include <exception>
#include <stdexcept>

namespace lcd {

RenderWindow::RenderWindow(QVulkanInstance& instance) {
    setSurfaceType(QSurface::VulkanSurface);
    setVulkanInstance(&instance);
}

// Before QWindow's destructor takes the surface away
RenderWindow::~RenderWindow() = default;

void RenderWindow::exposeEvent(QExposeEvent* /*event*/) {
    if (isExposed())
        requestUpdate();
}

bool RenderWindow::event(QEvent* event) {
    if (event->type() == QEvent::UpdateRequest) {
        drawFrame();
        return true;
    }
    if (event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
        renderer_.reset();
    return QWindow::event(event);
}

void RenderWindow::drawFrame() {
    if (failed_ || !isExposed())
        return;
    try {
        if (!renderer_) {
            const VkSurfaceKHR surface = QVulkanInstance::surfaceForWindow(this);
            if (surface == VK_NULL_HANDLE)
                throw std::runtime_error("Qt gave the window no Vulkan surface");
            renderer_ = std::make_unique<Renderer>(vulkanInstance()->vkInstance(), surface);
        }
        // Qt's sizes are in units that the screen's scaling multiplies
        const QSize pixels = (QSizeF(size()) * devicePixelRatio()).toSize();
        const bool shown = renderer_->drawFrame(
            {static_cast<std::uint32_t>(pixels.width()), static_cast<std::uint32_t>(pixels.height())});
        if (shown) {
            vulkanInstance()->presentQueued(this);
            if (onFrame)
                onFrame();
        }
    } catch (const std::exception& e) {
        failed_ = true;
        renderer_.reset();
        if (onError)
            onError(QString::fromUtf8(e.what()));
        return;
    }
    requestUpdate();
}

} // namespace lcd
