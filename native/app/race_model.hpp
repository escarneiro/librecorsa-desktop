#pragma once

#include "app/race_drivers.hpp"
#include "audio/car_sound.hpp"
#include "hud/race_control.hpp"
#include "hud/race_feed.hpp"
#include "hud/race_tables.hpp"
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

/// The race against the computer's drivers as the screens show it: the lights, the order and the gaps, what
/// happens to whom, and the result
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
    /// After qualifying, before the lights: how long yet (whole s), 0 otherwise
    Q_PROPERTY(int startsIn READ startsIn NOTIFY changed)
    /// And the grid that it made, the first first: {code, player, lap}, empty otherwise
    Q_PROPERTY(QVariantList qualifiers READ qualifiers NOTIFY changed)
    /// Seconds for moving before the lights went out, 0 for none
    Q_PROPERTY(int jumpPenalty READ jumpPenalty NOTIFY changed)
    /// From the lights to the player's first move (ms), -1 for none
    Q_PROPERTY(int reaction READ reaction NOTIFY changed)
    /// The player's race ended without the flag: {title, why}, else empty
    Q_PROPERTY(QVariantMap out READ out NOTIFY changed)
    /// The page after it, once the player has finished or is out: {rows: [{place, code, colour, player,
    /// gained, moved, laps, penalty, time, tone, why, best, fastest}], out, badge, laps, state, closed, mine,
    /// detail, started, limits}, the winner first. `moved` is whether `gained` is known, `mine` the player's
    /// own row
    Q_PROPERTY(QVariantMap results READ results NOTIFY resultsChanged)

    /// The order window's header: {flag ("none", "green", "finalLap", "finish", "disqualified", "retired",
    /// "yellow", "doubleYellow", "blue"), word, note, counter, of, lastLap}
    Q_PROPERTY(QVariantMap header READ header NOTIFY orderChanged)
    /// And its rows: {code, colour, player, position, out, finished, penalty, compound, trend, gap, last}
    Q_PROPERTY(QVariantList order READ order NOTIFY orderChanged)
    /// Some are left out under the leader
    Q_PROPERTY(bool orderBroken READ orderBroken NOTIFY orderChanged)
    /// The gaps are to the leader, not to the player
    Q_PROPERTY(bool toLeader READ toLeader NOTIFY orderChanged)
    /// What has just happened to somebody: {id, kind, code, colour, player, detail, compound, leaving}, or
    /// empty
    Q_PROPERTY(QVariantMap card READ card NOTIFY cardChanged)
    /// What race control says: {id, kind, tone, icon, flag, urgent, badge, text, detail}, or empty
    Q_PROPERTY(QVariantMap call READ call NOTIFY callChanged)
    /// Behind the virtual safety car: {flag, tone, badge, spare, tooFast, text, ring, urgent}, or empty
    Q_PROPERTY(QVariantMap safetyCar READ safetyCar NOTIFY flagsChanged)
    /// The flag that a room's race director shows, and what the player has to serve in the pits: as
    /// `safetyCar`, with {icon} where there is no flag; or empty
    Q_PROPERTY(QVariantMap director READ director NOTIFY directorChanged)
    Q_PROPERTY(QVariantMap toServe READ toServe NOTIFY directorChanged)
    /// The flag that is out where the player is: {flag, tone, badge, text, ring, urgent, big}, or empty while
    /// race control says something; a new blue one is big for a moment, whatever it says
    Q_PROPERTY(QVariantMap flag READ flag NOTIFY flagsChanged)
    /// Two who fight for a place: {id, title, ahead, behind, gap, forecast}, or empty
    Q_PROPERTY(QVariantMap battle READ battle NOTIFY battleChanged)
    /// The leader has just started the last lap
    Q_PROPERTY(bool finalLap READ finalLap NOTIFY finalLapChanged)
    /// The pause menu's line: "Lap 3 of 10", or with the time left, and "P2 of 12"
    Q_PROPERTY(QString lapLine READ lapLine NOTIFY changed)
    Q_PROPERTY(QString placeLine READ placeLine NOTIFY changed)
    /// The player's place, and of how many
    Q_PROPERTY(int position READ position NOTIFY changed)
    Q_PROPERTY(int field READ field NOTIFY changed)

public:
    using QObject::QObject;

    /// A frame of the driven car, in a race or in none
    /// @param launchRevs `launchRevs` of the car
    /// @param nowMs as HudModel::update's
    /// @param waits the car stands still for a menu: cards and battles aren't seen meanwhile
    /// @returns the tone that is due
    std::optional<RaceCue> update(const DriveState& car, const std::array<double, 2>& launchRevs,
                                  const PlayerSettings& settings, const RaceDrivers& drivers, double nowMs,
                                  bool waits);
    /// The blue flag came up for a new car in that frame: the spotter's to say
    bool blueCalled() const { return blueCalled_; }
    /// No car is driven
    void clear();

    bool shown() const { return state_ != nullptr; }
    QString phase() const;
    int lights() const { return state_ ? state_->lights : 0; }
    QVariantMap rolling() const;
    QVariantMap launch() const;
    int startsIn() const;
    QVariantList qualifiers() const;
    int jumpPenalty() const;
    int reaction() const { return state_ && state_->reaction ? static_cast<int>(*state_->reaction) : -1; }
    QVariantMap out() const;
    QVariantMap results() const { return results_; }
    QVariantMap header() const;
    QVariantList order() const;
    bool orderBroken() const { return window_.broken; }
    bool toLeader() const { return toLeader_; }
    QVariantMap card() const { return card_; }
    QVariantMap call() const { return call_; }
    QVariantMap safetyCar() const { return safetyCar_; }
    QVariantMap director() const { return director_; }
    QVariantMap toServe() const { return toServe_; }
    QVariantMap flag() const { return flag_; }
    QVariantMap battle() const { return battle_; }
    bool finalLap() const { return finalLap_; }
    QString lapLine() const;
    QString placeLine() const;
    int position() const { return state_ ? static_cast<int>(state_->position) : 0; }
    int field() const { return state_ ? static_cast<int>(state_->order.size()) : 0; }

    /// The grid as it will line up, the front first: {code, colour, player}. Luck in the others' order isn't
    /// foreseen, and a player with a place by chance is left out.
    static QVariantList grid(const PlayerSettings& settings);

signals:
    void changed();
    void startChanged();
    void resultsChanged();
    void orderChanged();
    void cardChanged();
    void callChanged();
    void flagsChanged();
    void directorChanged();
    void battleChanged();
    void finalLapChanged();

private:
    /// Another race: nothing of the last one's cards and battles
    void forget();
    void showOrder(const PlayerSettings& settings, const RaceDrivers& drivers);
    void showResults();
    void showCall(const PlayerSettings& settings);
    /// After showCall
    /// @returns how the blue flag is heard
    hud::BlueFlagCue::Heard showFlags(const PlayerSettings& settings, double speed, double nowMs);
    /// @param fresh the race has moved on since the last time
    /// @param own the player drives: only their own battles count
    void showFeed(bool fresh, bool cards, bool own, double nowMs);

    std::shared_ptr<const RaceState> state_;
    std::optional<hud::RollingBoard> board_;
    std::optional<hud::LaunchCue> cue_;
    RaceDrivers drivers_;
    hud::RaceHeader header_;
    hud::OrderWindow window_;
    bool toLeader_ = false;
    QVariantMap results_;
    hud::RaceEventDetector events_;
    hud::RaceCards cards_;
    hud::BattleTracker battles_;
    hud::FinalLapCue lastLap_;
    QVariantMap card_;
    QVariantMap call_;
    QVariantMap safetyCar_;
    QVariantMap director_;
    QVariantMap toServe_;
    QVariantMap flag_;
    hud::BlueFlagCue blueCue_;
    bool blueCalled_ = false;
    /// Whose blue flag it is, and since when (ms)
    std::optional<std::size_t> blueFor_;
    double blueSince_ = 0.0;
    QVariantMap battle_;
    bool finalLap_ = false;
    std::optional<hud::Battle> fight_;
    /// The player's, of the track limits
    int strikes_ = 0;
};

} // namespace lcd
