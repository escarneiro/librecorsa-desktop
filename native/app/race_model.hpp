#pragma once

#include "sim/race.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <memory>

namespace lcd {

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
    /// Once the player has finished or is out: {place, code, colour, player, time, best, out}, the winner
    /// first
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    /// They don't change any more
    Q_PROPERTY(bool closed READ closed NOTIFY changed)

public:
    using QObject::QObject;

    /// A frame of the driven car's race
    /// @param state nullptr while it is in none
    void update(const std::shared_ptr<const RaceState>& state);

    bool shown() const { return state_ != nullptr; }
    QString phase() const;
    int lights() const { return state_ ? state_->lights : 0; }
    QVariantList results() const;
    bool closed() const { return state_ && state_->closed; }

    /// The grid as it will line up, the front first: {code, colour, player}. Luck in the others' order isn't
    /// foreseen, and a player with a place by chance is left out.
    static QVariantList grid(const PlayerSettings& settings);

signals:
    void changed();

private:
    std::shared_ptr<const RaceState> state_;
};

} // namespace lcd
