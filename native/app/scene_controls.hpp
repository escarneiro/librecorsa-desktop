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
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    SceneControls();

    bool spinning() const { return spinning_; }
    void setSpinning(bool spinning);
    QString status() const { return status_; }
    void setStatus(const QString& status);

    /// The scene now. Moves by the clock, whatever the frame rate.
    SceneState state();
    /// Mouse and keyboard events that the interface didn't take
    void handle(QEvent* event);

signals:
    void spinningChanged();
    void statusChanged();

private:
    using Clock = std::chrono::steady_clock;

    bool spinning_ = true;
    QString status_;
    double yaw_;
    double pitch_;
    double distance_;
    Clock::time_point since_ = Clock::now();
    bool dragging_ = false;
    QPointF dragFrom_;
};

} // namespace lcd
