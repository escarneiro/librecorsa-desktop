#include "app/scene_controls.hpp"

#include <QKeyEvent>
#include <QMouseEvent>

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kTurn = 2.0 * std::numbers::pi;
constexpr double kSpinPerSecond = kTurn / 8.0;
constexpr double kPerPixel = 0.01;
constexpr double kPerKey = kTurn / 72.0;

} // namespace

void SceneControls::setSpinning(bool spinning) {
    if (spinning == spinning_)
        return;
    spinning_ = spinning;
    emit spinningChanged();
}

void SceneControls::setStatus(const QString& status) {
    if (status == status_)
        return;
    status_ = status;
    emit statusChanged();
}

SceneState SceneControls::state() {
    const auto now = Clock::now();
    if (spinning_)
        angle_ += kSpinPerSecond * std::chrono::duration<double>(now - since_).count();
    since_ = now;
    angle_ = std::remainder(angle_, kTurn);
    return {static_cast<float>(angle_)};
}

void SceneControls::handle(QEvent* event) {
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        dragging_ = true;
        dragX_ = static_cast<QMouseEvent*>(event)->position().x();
        break;
    case QEvent::MouseMove:
        if (dragging_) {
            const double x = static_cast<QMouseEvent*>(event)->position().x();
            angle_ += (x - dragX_) * kPerPixel;
            dragX_ = x;
        }
        break;
    case QEvent::MouseButtonRelease:
        dragging_ = false;
        break;
    case QEvent::KeyPress: {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Left)
            angle_ -= kPerKey;
        else if (key == Qt::Key_Right)
            angle_ += kPerKey;
        break;
    }
    default:
        break;
    }
}

} // namespace lcd
