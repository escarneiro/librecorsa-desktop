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
constexpr double kFarthest = 1500.0;
/// Over the car's and the road's origins
constexpr float kCarMiddle = 0.6F;
constexpr float kOverRoad = 1.0F;
/// 60 m/s: the Test Pad in half a minute
constexpr double kFlightSpeed = 60.0;
/// Closer for each click of the mouse wheel
constexpr double kZoom = 1.12;
/// Qt's count for one click
constexpr double kWheelClick = 120.0;

} // namespace

SceneControls::SceneControls(const Track& track) : track_(track), view_{0.65, 0.2, 8.0} {
    // The first place on the grid, or the start line
    if (track.data().grid.empty()) {
        car_ = roadAt(0.0);
    } else {
        const GridSlot& slot = track.data().grid[0];
        car_ = {{static_cast<float>(slot.position.x), static_cast<float>(slot.position.y),
                 static_cast<float>(slot.position.z)},
                slot.yaw};
    }
}

SceneControls::Subject SceneControls::roadAt(double metres) const {
    const TrackSample road = track_.sampleAt(metres);
    return {{static_cast<float>(road.position.x), static_cast<float>(road.position.y),
             static_cast<float>(road.position.z)},
            std::atan2(road.tangent.x, road.tangent.z)};
}

void SceneControls::setSpinning(bool spinning) {
    if (spinning == spinning_)
        return;
    spinning_ = spinning;
    emit spinningChanged();
}

void SceneControls::setFlying(bool flying) {
    if (flying == flying_)
        return;
    flying_ = flying;
    if (flying) {
        before_ = view_;
        flown_ = 0.0;
        setSpinning(false);
        // From behind and above
        view_ = {std::numbers::pi, 0.25, 30.0};
    } else {
        view_ = before_;
    }
    emit flyingChanged();
}

void SceneControls::setStatus(const QString& status) {
    if (status == status_)
        return;
    status_ = status;
    emit statusChanged();
}

void SceneControls::takePictureFrom(double yaw, double pitch, double distance, std::optional<double> metres) {
    view_ = {yaw, std::clamp(pitch, kLowest, kHighest), std::clamp(distance, kNearest, kFarthest)};
    setSpinning(false);
    still_ = metres;
    forPictures_ = true;
    emit forPicturesChanged();
}

SceneState SceneControls::state() {
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - since_).count();
    since_ = now;
    if (spinning_)
        view_.yaw += kSpinPerSecond * seconds;
    view_.yaw = std::remainder(view_.yaw, kTurn);
    if (flying_)
        flown_ = std::fmod(flown_ + kFlightSpeed * seconds, track_.length());

    const bool road = flying_ || still_;
    const Subject subject = road ? roadAt(still_.value_or(flown_)) : car_;
    SceneState state;
    state.car = placement(car_.at, static_cast<float>(car_.heading));
    state.camera.target = subject.at;
    state.camera.target[1] += road ? kOverRoad : kCarMiddle;
    state.camera.yaw = static_cast<float>(std::remainder(subject.heading + view_.yaw, kTurn));
    state.camera.pitch = static_cast<float>(view_.pitch);
    state.camera.distance = static_cast<float>(view_.distance);
    return state;
}

void SceneControls::handle(QEvent* event) {
    const auto turn = [this](double yaw, double pitch) {
        view_.yaw += yaw;
        view_.pitch = std::clamp(view_.pitch + pitch, kLowest, kHighest);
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
        view_.distance = std::clamp(view_.distance * std::pow(kZoom, -clicks), kNearest, kFarthest);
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
