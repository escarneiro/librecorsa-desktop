#include "app/scene_controls.hpp"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

constexpr double kTurn = 2.0 * std::numbers::pi;
constexpr double kSpinPerSecond = kTurn / 24.0;
constexpr double kPerPixel = 0.006;
constexpr double kPerKey = kTurn / 72.0;
/// Short of straight up, and a little from below
constexpr double kHighest = 1.5;
constexpr double kLowest = -0.3;
constexpr double kNearest = 1.5;
constexpr double kFarthest = 40.0;
/// Closer for each click of the mouse wheel
constexpr double kZoom = 1.12;
/// Qt's count for one click
constexpr double kWheelClick = 120.0;

} // namespace

SceneControls::SceneControls() : yaw_(0.65), pitch_(0.2), distance_(8.0) {}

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

void SceneControls::takePictureFrom(double yaw, double pitch, double distance) {
    yaw_ = yaw;
    pitch_ = std::clamp(pitch, kLowest, kHighest);
    distance_ = std::clamp(distance, kNearest, kFarthest);
    setSpinning(false);
    forPictures_ = true;
    emit forPicturesChanged();
}

SceneState SceneControls::state() {
    const auto now = Clock::now();
    if (spinning_)
        yaw_ += kSpinPerSecond * std::chrono::duration<double>(now - since_).count();
    since_ = now;
    yaw_ = std::remainder(yaw_, kTurn);
    SceneState state;
    state.camera.target = {0.0F, 0.6F, 0.0F};
    state.camera.yaw = static_cast<float>(yaw_);
    state.camera.pitch = static_cast<float>(pitch_);
    state.camera.distance = static_cast<float>(distance_);
    return state;
}

void SceneControls::handle(QEvent* event) {
    const auto turn = [this](double yaw, double pitch) {
        yaw_ += yaw;
        pitch_ = std::clamp(pitch_ + pitch, kLowest, kHighest);
    };
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        dragging_ = true;
        dragFrom_ = static_cast<QMouseEvent*>(event)->position();
        break;
    case QEvent::MouseMove:
        if (dragging_) {
            const QPointF at = static_cast<QMouseEvent*>(event)->position();
            // The car follows the mouse, so the camera goes the other way
            turn((dragFrom_.x() - at.x()) * kPerPixel, (at.y() - dragFrom_.y()) * kPerPixel);
            dragFrom_ = at;
        }
        break;
    case QEvent::MouseButtonRelease:
        dragging_ = false;
        break;
    case QEvent::Wheel: {
        const double clicks = static_cast<QWheelEvent*>(event)->angleDelta().y() / kWheelClick;
        distance_ = std::clamp(distance_ * std::pow(kZoom, -clicks), kNearest, kFarthest);
        break;
    }
    case QEvent::KeyPress:
        switch (static_cast<QKeyEvent*>(event)->key()) {
        case Qt::Key_Left:
            turn(-kPerKey, 0.0);
            break;
        case Qt::Key_Right:
            turn(kPerKey, 0.0);
            break;
        case Qt::Key_Up:
            turn(0.0, kPerKey);
            break;
        case Qt::Key_Down:
            turn(0.0, -kPerKey);
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

} // namespace lcd
