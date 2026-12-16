#pragma once

#include "content/car_rig.hpp"
#include "content/recorded_drive.hpp"
#include "render/renderer.hpp"
#include "sim/chase_camera.hpp"
#include "sim/track.hpp"

#include <QObject>
#include <QPointF>

#include <chrono>
#include <filesystem>
#include <optional>

class QEvent;

namespace lcd {

/// The car on its place at the start or driving a recorded lap, and the camera around it, on it or flying
/// along the lap, as the interface (Main.qml), the mouse and the keyboard control it
class SceneControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool spinning READ spinning WRITE setSpinning NOTIFY spinningChanged)
    Q_PROPERTY(bool flying READ flying WRITE setFlying NOTIFY flyingChanged)
    Q_PROPERTY(bool driving READ driving WRITE setDriving NOTIFY drivingChanged)
    Q_PROPERTY(QString seat READ seatName NOTIFY seatChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(bool forPictures READ forPictures NOTIFY forPicturesChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    /// Where a driving car is watched from
    enum class Seat { Chase, Cockpit, Around };

    /// @param track, car have to last as long as this
    /// @param recording a drive to play (RecordedDrive), read when it is first asked for
    SceneControls(const Track& track, const CarRig& car, std::filesystem::path recording);

    /// Where the camera is around its subject
    struct View {
        double yaw;
        double pitch;
        double distance;
    };
    const View& view() const { return view_; }

    bool spinning() const { return spinning_; }
    void setSpinning(bool spinning);
    /// Along the lap, from the start line
    bool flying() const { return flying_; }
    void setFlying(bool flying);
    /// The recorded lap, again and again
    bool driving() const { return driving_; }
    void setDriving(bool driving);
    Seat seat() const { return seat_; }
    QString seatName() const;
    /// The next place to watch from
    Q_INVOKABLE void changeSeat();
    /// Why the recording doesn't play, or empty
    QString problem() const { return problem_; }
    QString status() const { return status_; }
    void setStatus(const QString& status);

    /// Whether only the scene should show
    bool forPictures() const { return forPictures_; }
    /// Stays still here, as in OrbitCamera, and hides the interface
    /// @param metres look at the road this far round the lap, with a yaw of 0 in front of cars that come by,
    /// rather than at the car
    void takePictureFrom(double yaw, double pitch, double distance, std::optional<double> metres);
    /// Stays at this moment of the recorded drive, and hides the interface
    /// @returns whether there is a recording; otherwise problem() says why not
    bool takePictureAt(double seconds, Seat seat);

    /// The scene now. Moves by the clock, whatever the frame rate.
    SceneState state();
    /// Mouse and keyboard events that the interface didn't take
    void handle(QEvent* event);

signals:
    void spinningChanged();
    void flyingChanged();
    void drivingChanged();
    void seatChanged();
    void problemChanged();
    void statusChanged();
    void forPicturesChanged();

private:
    using Clock = std::chrono::steady_clock;
    /// What the camera looks at, and which way that faces
    struct Subject {
        Vec3 at;
        double heading;
    };

    Subject roadAt(double metres) const;
    bool loadRecording();
    /// The recording's car as it is now
    CarPose drivenPose() const;
    Camera fromCockpit(const CarPose& car) const;

    const Track& track_;
    const CarRig& rig_;
    /// On the grid
    CarPose parked_;
    std::filesystem::path recordingFile_;
    std::optional<RecordedDrive> recording_;
    bool driving_ = false;
    /// Seconds into the recording
    double driven_ = 0.0;
    bool paused_ = false;
    Seat seat_ = Seat::Chase;
    ChaseCamera chase_;
    QString problem_;
    bool spinning_ = true;
    bool flying_ = false;
    bool forPictures_ = false;
    QString status_;
    View view_;
    /// Around the standing car, while flying or driving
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
