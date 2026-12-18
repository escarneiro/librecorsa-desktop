#pragma once

#include "app/hud_model.hpp"
#include "audio/car_sound_player.hpp"
#include "content/car_rig.hpp"
#include "content/recorded_drive.hpp"
#include "input/driving.hpp"
#include "input/force_feedback.hpp"
#include "render/renderer.hpp"
#include "sim/chase_camera.hpp"
#include "sim/drive_thread.hpp"
#include "sim/track.hpp"

#include <QObject>
#include <QPointF>

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>

class QEvent;

namespace lcd {

/// The car on its place at the start, driven by the player, the autopilot or along a recorded lap, and the
/// camera around it, on it or flying along the lap, as the interface (Main.qml), the mouse, the keyboard and a
/// gamepad control it
class SceneControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool spinning READ spinning WRITE setSpinning NOTIFY spinningChanged)
    Q_PROPERTY(bool flying READ flying WRITE setFlying NOTIFY flyingChanged)
    Q_PROPERTY(bool driving READ driving WRITE setDriving NOTIFY drivingChanged)
    Q_PROPERTY(bool canAutopilot READ canAutopilot CONSTANT)
    Q_PROPERTY(bool live READ live WRITE setLive NOTIFY liveChanged)
    Q_PROPERTY(bool autopilot READ autopilot WRITE setAutopilot NOTIFY autopilotChanged)
    Q_PROPERTY(QString instruments READ instruments NOTIFY instrumentsChanged)
    Q_PROPERTY(QString seat READ seatName NOTIFY seatChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(bool forPictures READ forPictures NOTIFY forPicturesChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool forceFeedback READ forceFeedback WRITE setForceFeedback NOTIFY forceFeedbackChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    /// The HUD while a car is driven live (HudModel)
    Q_PROPERTY(QObject* hud READ hud CONSTANT)

public:
    /// Where a driving car is watched from
    enum class Seat { Chase, Cockpit, Around };

    /// @param track, car have to last as long as this
    /// @param recording a drive to play (RecordedDrive), read when it is first asked for
    /// @param data the car's physics. Without them it can't be driven.
    SceneControls(const Track& track, const CarRig& car, std::filesystem::path recording,
                  std::optional<CarData> data);

    /// Where the camera is around its subject
    struct View {
        double yaw;
        double pitch;
        double distance;
    };
    const View& view() const { return view_; }
    QObject* hud() { return &hud_; }

    bool spinning() const { return spinning_; }
    void setSpinning(bool spinning);
    /// Along the lap, from the start line
    bool flying() const { return flying_; }
    void setFlying(bool flying);
    /// The recorded lap, again and again
    bool driving() const { return driving_; }
    void setDriving(bool driving);
    bool canAutopilot() const { return data_.has_value(); }
    /// The car's own physics from the grid, driven by the player with the keys and a gamepad, or by the
    /// autopilot. While no pictures are drawn it waits.
    bool live() const { return live_ != nullptr; }
    void setLive(bool live);
    /// The autopilot drives the live car, which starts it. Without it the player drives, and the player taking
    /// the controls stops it.
    bool autopilot() const { return live_ != nullptr && autopilot_; }
    void setAutopilot(bool drives);
    /// The live car's steering, from -1 left to 1
    std::optional<double> playerSteering() const;
    /// The gamepad and the wheel to drive with now, if any: a wheel leaves the gamepad alone
    void setGamepad(const std::optional<PadReading>& pad) { pad_ = pad; }
    void setWheel(const std::optional<WheelReading>& wheel) { wheel_ = wheel; }
    /// The wheel pulls as the car does while the player drives the live car with it
    bool forceFeedback() const { return forceFeedback_; }
    void setForceFeedback(bool on);
    /// Something else has the wheel's force for now, such as its test
    void setWheelBusy(bool busy) { wheelBusy_ = busy; }
    /// The live car stands still, and the wheel goes limp
    bool paused() const { return live_ != nullptr && livePaused_; }
    void setPaused(bool paused);
    /// What the live car sounds like: played while it is live. Without it the car is silent.
    void setCarSound(std::shared_ptr<const CarSoundFiles> files, CarSoundSource source);
    bool hasCarSound() const { return soundFiles_ != nullptr; }
    /// Whether it has played since the program started, and the gaps in it so far
    bool carSoundPlayed() const { return soundPlayed_; }
    int carSoundGaps() const { return soundGaps_ + (sound_ ? sound_->gaps() : 0); }
    /// How the simulation keeps time, while the car is driven
    std::optional<DriveStats> driveStats() const;
    /// Speed, gear and lap time of the driven car, or empty
    QString instruments() const { return instruments_; }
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
    void liveChanged();
    void autopilotChanged();
    void instrumentsChanged();
    void seatChanged();
    void problemChanged();
    void statusChanged();
    void forPicturesChanged();
    void forceFeedbackChanged();
    void pausedChanged();

private:
    using Clock = std::chrono::steady_clock;
    /// What the camera looks at, and which way that faces
    struct Subject {
        Vec3 at;
        double heading;
    };

    Subject roadAt(double metres) const;
    bool loadRecording();
    /// Starts watching a car that drives, or goes back to the standing one
    void watch(bool driven);
    /// @returns whether it is one of the keys to drive with
    bool driveKey(int key, bool down);
    void readInstruments(const DriveState& car);
    /// Opens or closes the wheel's force, as it is wanted now
    void feel();
    void stopFeeling();
    /// The recording's car as it is now
    CarPose drivenPose() const;
    Camera fromCockpit(const CarPose& car, const CarShape& shape) const;

    const Track& track_;
    const CarRig& rig_;
    /// On the grid
    CarPose parked_;
    std::filesystem::path recordingFile_;
    std::optional<RecordedDrive> recording_;
    bool driving_ = false;
    std::optional<CarData> data_;
    HudModel hud_;
    std::shared_ptr<const CarSoundFiles> soundFiles_;
    CarSoundSource soundSource_;
    std::unique_ptr<CarSoundPlayer> sound_;
    bool soundPlayed_ = false;
    /// Of the players gone
    int soundGaps_ = 0;
    /// Outlives `live_`, which uses it
    std::unique_ptr<ForceFeedback> feel_;
    std::unique_ptr<DriveThread> live_;
    bool forceFeedback_ = false;
    bool wheelBusy_ = false;
    bool livePaused_ = false;
    std::uint32_t feelDevice_ = 0;
    bool autopilot_ = false;
    DrivingControls controls_;
    HeldKeys held_;
    KeyPresses pressed_;
    std::optional<PadReading> pad_;
    std::optional<WheelReading> wheel_;
    QString instruments_;
    /// Of the drive, when `instruments_` was last written
    std::uint64_t instrumentsAt_ = 0;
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
