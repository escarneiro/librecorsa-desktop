#pragma once

#include "app/race_drivers.hpp"
#include "app/rerun.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <vector>

namespace lcd {

/// The open replay for its bar and the followed car's HUD (ReplayBar.qml, ReplayHud.qml): where it is, how it
/// goes on, and whom it follows
class ReplayModel : public QObject {
    Q_OBJECT
    // Of what is recorded, from its start (s)
    Q_PROPERTY(double time READ time NOTIFY changed)
    Q_PROPERTY(double length READ length NOTIFY opened)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(double speed READ speed NOTIFY changed)
    /// Where the player's laps begin: {lap, time}
    Q_PROPERTY(QVariantList laps READ laps NOTIFY opened)
    /// Only the last so many of the run are there; 0 for all of it
    Q_PROPERTY(int minutes READ minutes NOTIFY opened)
    Q_PROPERTY(int cars READ cars NOTIFY opened)
    /// What is worth watching again: {time, kind, car, other}, the kinds as the web's, the cars by their
    /// codes
    Q_PROPERTY(QVariantList highlights READ highlights NOTIFY opened)
    /// Which of them is played, while they are one after another; else -1
    Q_PROPERTY(int highlight READ highlight NOTIFY changed)
    /// The followed one: {code, colour, player}
    Q_PROPERTY(QVariantMap car READ car NOTIFY carChanged)
    /// {kmh, gear, throttle, brake, steering, position, of, pit, offTrack}; the position is 0 outside a race.
    /// Empty at a moment without the car
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)

public:
    /// Of the driver's inputs, as far back as the HUD draws them (s)
    static constexpr double kTrace = 5.0;

    using QObject::QObject;

    /// @param rerun has to last until `close`
    void open(Rerun& rerun, const RaceDrivers& drivers);
    void close();
    /// Once a frame
    void update();

    double time() const { return rerun_ ? now_.time - rerun_->player.start() : 0.0; }
    double length() const { return rerun_ ? rerun_->player.end() - rerun_->player.start() : 0.0; }
    bool playing() const { return now_.playing; }
    double speed() const { return now_.speed; }
    QVariantList laps() const;
    int minutes() const;
    int cars() const { return static_cast<int>(cars_.size()); }
    QVariantList highlights() const;
    int highlight() const { return now_.highlight; }
    QVariantMap car() const;
    QVariantMap view() const;
    std::vector<Replay::Inputs> inputs() const {
        return rerun_ ? rerun_->inputs(kTrace) : std::vector<Replay::Inputs>{};
    }

    void pretendHighlights(std::vector<ReplayHighlight> list);

    Q_INVOKABLE void toggle();
    /// To a time as `time`, or on from it
    Q_INVOKABLE void seek(double time);
    Q_INVOKABLE void seekBy(double seconds) { seek(time() + seconds); }
    Q_INVOKABLE void setSpeed(double speed);
    Q_INVOKABLE void step(int by);
    /// The next one, or with -1 the one before
    Q_INVOKABLE void nextCar(int by);
    Q_INVOKABLE void playHighlights();
    Q_INVOKABLE void skipHighlight();
    Q_INVOKABLE void leaveHighlights();

signals:
    void opened();
    void changed();
    void carChanged();
    /// It isn't where it would have been: the sound starts over
    void jumped();
    /// Another place, or another car: the camera too
    void cut();

private:
    std::size_t place() const;

    Rerun* rerun_ = nullptr;
    /// The player's first, then by their codes
    std::vector<int> cars_;
    RaceDrivers drivers_;
    struct Now {
        double time = 0.0;
        bool playing = false;
        double speed = 1.0;
        int car = ReplayCar::kPlayer;
        int highlight = -1;
        std::optional<ReplayView> view{};

        bool operator==(const Now&) const = default;
    };
    Now now_;
};

} // namespace lcd
