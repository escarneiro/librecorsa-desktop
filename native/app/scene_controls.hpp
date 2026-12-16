#pragma once

#include "render/renderer.hpp"

#include <QObject>
#include <QPointF>

#include <chrono>

class QEvent;

namespace lcd {

/// The camera around the car, as the interface (Main.qml), the mouse and the keyboard control it
class SceneControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool spinning READ spinning WRITE setSpinning NOTIFY spinningChanged)
    Q_PROPERTY(bool forPictures READ forPictures NOTIFY forPicturesChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    SceneControls();

    bool spinning() const { return spinning_; }
    void setSpinning(bool spinning);
    QString status() const { return status_; }
    void setStatus(const QString& status);

    /// Whether only the scene should show
    bool forPictures() const { return forPictures_; }
    /// Stays still here, as in OrbitCamera, and hides the interface
    void takePictureFrom(double yaw, double pitch, double distance);

    /// The scene now. Moves by the clock, whatever the frame rate.
    SceneState state();
    /// Mouse and keyboard events that the interface didn't take
    void handle(QEvent* event);

signals:
    void spinningChanged();
    void statusChanged();
    void forPicturesChanged();

private:
    using Clock = std::chrono::steady_clock;

    bool spinning_ = true;
    bool forPictures_ = false;
    QString status_;
    double yaw_;
    double pitch_;
    double distance_;
    Clock::time_point since_ = Clock::now();
    bool dragging_ = false;
    QPointF dragFrom_;
};

} // namespace lcd
