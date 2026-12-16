#pragma once

#include "render/renderer.hpp"
#include "sim/track.hpp"

#include <QObject>
#include <QPointF>

#include <chrono>
#include <optional>

class QEvent;

namespace lcd {

/// The car on its place at the start, and the camera around it or flying along the lap, as the interface
/// (Main.qml), the mouse and the keyboard control it
class SceneControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool spinning READ spinning WRITE setSpinning NOTIFY spinningChanged)
    Q_PROPERTY(bool flying READ flying WRITE setFlying NOTIFY flyingChanged)
    Q_PROPERTY(bool forPictures READ forPictures NOTIFY forPicturesChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    /// @param track has to last as long as this
    explicit SceneControls(const Track& track);

    bool spinning() const { return spinning_; }
    void setSpinning(bool spinning);
    /// Along the lap, from the start line
    bool flying() const { return flying_; }
    void setFlying(bool flying);
    QString status() const { return status_; }
    void setStatus(const QString& status);

    /// Whether only the scene should show
    bool forPictures() const { return forPictures_; }
    /// Stays still here, as in OrbitCamera, and hides the interface
    /// @param metres look at the road this far round the lap, with a yaw of 0 in front of cars that come by,
    /// rather than at the car
    void takePictureFrom(double yaw, double pitch, double distance, std::optional<double> metres);

    /// The scene now. Moves by the clock, whatever the frame rate.
    SceneState state();
    /// Mouse and keyboard events that the interface didn't take
    void handle(QEvent* event);

signals:
    void spinningChanged();
    void flyingChanged();
    void statusChanged();
    void forPicturesChanged();

private:
    using Clock = std::chrono::steady_clock;
    /// What the camera looks at, and which way that faces
    struct Subject {
        Vec3 at;
        double heading;
    };
    /// Where the camera is around its subject
    struct View {
        double yaw;
        double pitch;
        double distance;
    };

    Subject roadAt(double metres) const;

    const Track& track_;
    Subject car_;
    bool spinning_ = true;
    bool flying_ = false;
    bool forPictures_ = false;
    QString status_;
    View view_;
    /// The car's, while flying
    View before_{};
    /// Metres round the lap
    double flown_ = 0.0;
    /// Where on the lap a picture is taken, if it isn't of the car
    std::optional<double> still_;
    Clock::time_point since_ = Clock::now();
    bool dragging_ = false;
    QPointF dragFrom_;
};

} // namespace lcd
