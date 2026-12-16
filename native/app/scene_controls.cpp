#include "app/scene_controls.hpp"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <exception>
#include <numbers>
#include <utility>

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
constexpr double kPerDegree = std::numbers::pi / 180.0;

Vec3 single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// Seen from above: 0 is +z, a quarter turn +x
double headingOf(const Vector3& way) {
    return std::atan2(way.x, way.z);
}

} // namespace

SceneControls::SceneControls(const Track& track, const CarRig& car, std::filesystem::path recording)
    : track_(track), rig_(car), recordingFile_(std::move(recording)), view_{0.65, 0.2, 8.0} {
    // The first place on the grid, or the start line
    if (track.data().grid.empty()) {
        const TrackSample start = track.sampleAt(0.0);
        parked_ = car.atRest(start.position, headingOf(start.tangent));
    } else {
        const GridSlot& slot = track.data().grid[0];
        parked_ = car.atRest(slot.position, slot.yaw);
    }
}

SceneControls::Subject SceneControls::roadAt(double metres) const {
    const TrackSample road = track_.sampleAt(metres);
    return {single(road.position), headingOf(road.tangent)};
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
    if (flying)
        setDriving(false);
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

bool SceneControls::loadRecording() {
    if (recording_)
        return true;
    try {
        recording_.emplace(recordingFile_);
        problem_.clear();
    } catch (const std::exception& e) {
        problem_ = QString::fromUtf8(e.what());
    }
    emit problemChanged();
    return recording_.has_value();
}

void SceneControls::setDriving(bool driving) {
    if (driving == driving_ || (driving && !loadRecording()))
        return;
    if (driving)
        setFlying(false);
    driving_ = driving;
    if (driving) {
        before_ = view_;
        setSpinning(false);
        driven_ = 0.0;
        chase_.reset();
        // Reading it took a moment
        since_ = Clock::now();
        // From behind and above
        view_ = {std::numbers::pi, 0.2, 8.0};
    } else {
        view_ = before_;
    }
    emit drivingChanged();
}

QString SceneControls::seatName() const {
    switch (seat_) {
    case Seat::Chase:
        return "chase";
    case Seat::Cockpit:
        return "cockpit";
    case Seat::Around:
        break;
    }
    return "around the car";
}

void SceneControls::changeSeat() {
    if (seat_ == Seat::Around)
        seat_ = Seat::Chase;
    else
        seat_ = seat_ == Seat::Chase && rig_.driversEye() ? Seat::Cockpit : Seat::Around;
    emit seatChanged();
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

bool SceneControls::takePictureAt(double seconds, Seat seat) {
    setDriving(true);
    if (!driving_)
        return false;
    seat_ = seat;
    emit seatChanged();
    // The chase camera's place depends on the way there
    constexpr double frame = 1.0 / 60.0;
    for (driven_ = std::max(0.0, seconds - 10.0); driven_ < seconds; driven_ += frame)
        chase_.update(frame, drivenPose(), recording_->shape());
    driven_ = std::clamp(seconds, 0.0, recording_->length());
    paused_ = true;
    forPictures_ = true;
    emit forPicturesChanged();
    return true;
}

CarPose SceneControls::drivenPose() const {
    return recording_->at(driven_);
}

Camera SceneControls::fromCockpit(const CarPose& car) const {
    const CarRig::Eye& eye = *rig_.driversEye();
    const Vector3 seat = eye.position + Vector3{0.0, 0.0, recording_->shape().middle};
    const Vector3 position = car.position + rotated(seat, car.orientation);
    const Vector3 looking = rotated({0.0, std::sin(eye.pitch), std::cos(eye.pitch)}, car.orientation);
    return cameraAt(single(position), single(position + looking),
                    single(rotated({0.0, 1.0, 0.0}, car.orientation)),
                    static_cast<float>(eye.fieldOfViewDeg * kPerDegree));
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
    if (driving_ && !paused_)
        driven_ = std::fmod(driven_ + seconds, recording_->length());

    const CarPose car = driving_ ? drivenPose() : parked_;
    const CarShape shape = driving_ ? recording_->shape() : CarShape{};
    SceneState state;
    for (const Matrix& node : rig_.pose(car, shape))
        state.car.push_back(single(node));

    if (driving_ && seat_ == Seat::Chase) {
        const ChaseCamera::View view = chase_.update(paused_ ? 0.0 : seconds, car, shape);
        state.camera = cameraAt(single(view.position), single(view.lookAt), single(view.up),
                                static_cast<float>(view.fieldOfViewDeg * kPerDegree));
        return state;
    }
    if (driving_ && seat_ == Seat::Cockpit) {
        state.camera = fromCockpit(car);
        return state;
    }
    const bool road = flying_ || still_;
    const Subject subject =
        road ? roadAt(still_.value_or(flown_))
             : Subject{single(car.position), headingOf(rotated({0.0, 0.0, 1.0}, car.orientation))};
    OrbitCamera camera;
    camera.target = subject.at;
    camera.target[1] += road ? kOverRoad : kCarMiddle;
    camera.yaw = static_cast<float>(std::remainder(subject.heading + view_.yaw, kTurn));
    camera.pitch = static_cast<float>(view_.pitch);
    camera.distance = static_cast<float>(view_.distance);
    state.camera = camera.camera();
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
        case Qt::Key_C:
            changeSeat();
            break;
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
