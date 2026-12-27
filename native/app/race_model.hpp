#pragma once

#include "audio/car_sound.hpp"
#include "hud/start_board.hpp"
#include "sim/race.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <memory>
#include <optional>

namespace lcd {

struct DriveState;
struct PlayerSettings;

/// The race against the computer's drivers as the screens show it: the lights, where the player is, and the
/// result. For later (8.12): the order and the gaps on the HUD, its messages.
class RaceModel : public QObject {
    Q_OBJECT
    /// The driven car is in a race
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    /// "lights", "racing" or "finished"
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    /// Red ones, of five
    Q_PROPERTY(int lights READ lights NOTIFY changed)
    /// A rolling start's board: {limit, unit, headline, line, speed, zone ("slow", "hold", "fast"), filled,
    /// mark, count (0 for none), limited}, empty without one
    Q_PROPERTY(QVariantMap rolling READ rolling NOTIFY startChanged)
    /// Before a start by the clutch: {clutch, clutchIn, revs, revsUp}, empty otherwise
    Q_PROPERTY(QVariantMap launch READ launch NOTIFY startChanged)
    /// Seconds for moving before the lights went out, 0 for none
    Q_PROPERTY(int jumpPenalty READ jumpPenalty NOTIFY changed)
    /// From the lights to the player's first move (ms), -1 for none
    Q_PROPERTY(int reaction READ reaction NOTIFY changed)
    /// The player's race ended without the flag: {title, why}, else empty
    Q_PROPERTY(QVariantMap out READ out NOTIFY changed)
    /// Once the player has finished or is out: {place, code, colour, player, time, best, out}, the winner
    /// first
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    /// They don't change any more
    Q_PROPERTY(bool closed READ closed NOTIFY changed)

public:
    using QObject::QObject;

    /// A frame of the driven car, in a race or in none
    /// @param launchRevs `launchRevs` of the car
    /// @returns the tone that is due
    std::optional<RaceCue> update(const DriveState& car, const std::array<double, 2>& launchRevs,
                                  hud::SpeedUnit unit);
    /// No car is driven
    void clear();

    bool shown() const { return state_ != nullptr; }
    QString phase() const;
    int lights() const { return state_ ? state_->lights : 0; }
    QVariantMap rolling() const;
    QVariantMap launch() const;
    int jumpPenalty() const;
    int reaction() const { return state_ && state_->reaction ? static_cast<int>(*state_->reaction) : -1; }
    QVariantMap out() const;
    QVariantList results() const;
    bool closed() const { return state_ && state_->closed; }

    /// The grid as it will line up, the front first: {code, colour, player}. Luck in the others' order isn't
    /// foreseen, and a player with a place by chance is left out.
    static QVariantList grid(const PlayerSettings& settings);

signals:
    void changed();
    void startChanged();

private:
    std::shared_ptr<const RaceState> state_;
    std::optional<hud::RollingBoard> board_;
    std::optional<hud::LaunchCue> cue_;
};

} // namespace lcd
