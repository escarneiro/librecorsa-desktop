#pragma once

#include "hud/cars_about.hpp"
#include "hud/layout_parts.hpp"
#include "hud/run_book.hpp"
#include "hud/third_party.hpp"

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>
#include <optional>
#include <string>

namespace lcd {

class Track;
struct DriveState;
struct ForceReading;
struct RaceDrivers;
struct RaceState;

/// What the HUD's layouts after other projects' HUDs show beside the tables (`hud/third_party`,
/// `hud/tiny_pedal`), for QML: `HudModel` reads it from the car each frame, while one of them is up. Colours
/// are QColors.
class HudOthers : public QObject {
    Q_OBJECT
    /// The race's order, and who is near on the road: {car, code, colour, player, position, gap, laps (1 a
    /// lap or more ahead, -1 behind), nearest, status ("out", "finished", "pit" or empty), pit ("PIT 2.4"),
    /// best, last, fastest, fastestNow, ownBest, lap}; in Grand Prix only {code, player, position, gap,
    /// letter, ink}
    Q_PROPERTY(QVariantList order READ order NOTIFY orderChanged)
    Q_PROPERTY(QVariantList near READ near NOTIFY nearChanged)
    /// How many they have: the order's lines, and the cars each way on the road
    Q_PROPERTY(int orderLines MEMBER orderLines_)
    Q_PROPERTY(int nearEach MEMBER nearEach_)
    /// The laps driven, the newest first: {lap, time, valid, best, faster, delta ("+0.12", or "---"), behind
    /// ("+0.123" or empty), apart (the same of any lap)}
    Q_PROPERTY(QVariantList laps READ laps NOTIFY lapsChanged)
    /// The session's clock, or what is left of a race over a time; the same as "00:12:05"
    Q_PROPERTY(QString clock READ clock NOTIFY clockChanged)
    /// The lap, with a race's laps: {lap, of (0 without them), timed (a race over a time), done (sixteenths
    /// of the lap), sector}
    Q_PROPERTY(QVariantMap lap READ lap NOTIFY clockChanged)
    /// {count, of, near (the next one is a penalty), times}
    Q_PROPERTY(QVariantMap strikes READ strikes NOTIFY clockChanged)
    /// The running lap, the best and the last with two digits for the minutes
    Q_PROPERTY(QString running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString best READ best NOTIFY clockChanged)
    Q_PROPERTY(QString last READ last NOTIFY clockChanged)
    /// Anybody's best, the best sectors together, and what the delta foretells
    Q_PROPERTY(QString everybodysBest READ everybodysBest NOTIFY clockChanged)
    Q_PROPERTY(QString ideal READ ideal NOTIFY clockChanged)
    Q_PROPERTY(QString predicted READ predicted NOTIFY runningChanged)
    /// "RACE", "OUT LAP"... at the head of Grand Prix's order
    Q_PROPERTY(QString session READ session NOTIFY clockChanged)
    /// To the best lap, "−0.21s" or "N/A"; "−0.21" in Retro
    Q_PROPERTY(QString delta READ delta NOTIFY runningChanged)
    /// TinyPedal's rev bar: {share (0 to 1), zone ("normal", "safe", "redline", "over")}, and its delta's:
    /// {known, gain, from, width (%)}. Blocks: {boost (bar)}; Grand Prix: {share (of its lights), dial,
    /// shift}
    Q_PROPERTY(QVariantMap revs READ revs NOTIFY revsChanged)
    Q_PROPERTY(QVariantMap bar READ bar NOTIFY runningChanged)
    /// Blocks' three: {time (empty until done), colour, now}, and the row under them: {kind ("wrong",
    /// "finished", "yellow", "blue", "lastLap"), text}, or empty
    Q_PROPERTY(QVariantList sectors READ sectors NOTIFY flagsChanged)
    Q_PROPERTY(QVariantMap flag READ flag NOTIFY flagsChanged)
    /// {left, perLap, laps, minutes, end, missing (undefined without a race over laps), short, share, start,
    /// low, last (fewer than two laps), remaining ("00:12:05"), flag, flagGood}: words, "-.-" for the unknown
    Q_PROPERTY(QVariantMap fuel READ fuel NOTIFY fuelChanged)
    /// TinyPedal's row of flags: {word, fill}
    Q_PROPERTY(QVariantList flags READ flags NOTIFY flagsChanged)
    /// Each wheel, the front left first: {strips ({temp, fill, ink}), life, brake, brakeFill, brakeInk,
    /// pressure, offset, pressureInk}; in Grand Prix {temp, colour, wear, wearColour}
    Q_PROPERTY(QVariantList tyres READ tyres NOTIFY tyresChanged)
    /// And what changes all the time: {brake (0 to 1), abs, load, angle, slides, slips, height, low}
    Q_PROPERTY(QVariantList wheels READ wheels NOTIFY wheelsChanged)
    /// The tyres' letter and colour: {letter, colour}
    Q_PROPERTY(QVariantMap compound READ compound NOTIFY tyresChanged)
    /// {side, along, peak (G), rake (mm)}
    Q_PROPERTY(QVariantMap forces READ forces NOTIFY wheelsChanged)
    /// {box, active, stop, letter, colour}, or empty
    Q_PROPERTY(QVariantMap pit READ pit NOTIFY pitChanged)
    Q_PROPERTY(bool limiter READ limiter NOTIFY pitChanged)
    /// {sector, turn, slope}; in Retro {corner ("T4" or empty), name}
    Q_PROPERTY(QVariantMap road READ road NOTIFY roadChanged)
    /// {percent, front, rear, left, right, wheels}, colours, or empty for a whole car
    Q_PROPERTY(QVariantMap damage READ damage NOTIFY damageChanged)
    /// Head to Head's: {ahead, behind (each {car, code, place, best, last, gap, delta, slower (1, or -1 when
    /// the player's last lap was the quicker)}, or undefined), code, place, best, last}, or empty
    Q_PROPERTY(QVariantMap duel READ duel NOTIFY duelChanged)
    /// {left, right}: each {from, to} (%), or undefined
    Q_PROPERTY(QVariantMap sides READ sides NOTIFY sidesChanged)
    /// Of the force's meter: {amount (0 to 1), clips}
    Q_PROPERTY(QVariantMap force READ force NOTIFY forceChanged)
    /// {rain (%), wet, icon}
    Q_PROPERTY(QVariantMap weather READ weather NOTIFY clockChanged)

public:
    explicit HudOthers(QObject* parent = nullptr) : QObject(parent) {}

    /// "tinypedal", "irdashies", "racevision", "h2h", "retro", "blocks" or "grand-prix"; any other shows
    /// nothing of this
    void setLayout(const std::string& layout);
    /// @param leader the order's gaps are to the leader
    void setGaps(bool leader) { leader_ = leader; }

    struct About {
        std::uint64_t runId = 0;
        double nowMs = 0.0;
        /// As the player counts them
        int lap = 1;
        /// Driven in this run
        double seconds = 0.0;
        double lapLength = 0.0;
        const RaceDrivers& drivers;
        const hud::Radar& radar;
        const hud::RunBook& book;
        const Track& track;
        const std::optional<ForceReading>& force;
        hud::PressureUnit pressure = hud::PressureUnit::Bar;
    };
    void update(const DriveState& car, const hud::BladeInputs& in, const About& about);

    const hud::PedalTrail& trail() const { return trail_; }
    double trailNow() const { return trailNow_; }

    QVariantList order() const { return order_; }
    QVariantList near() const { return near_; }
    QVariantList laps() const { return laps_; }
    QString clock() const { return clocks_.clock; }
    QVariantMap lap() const { return clocks_.lap; }
    QVariantMap strikes() const { return clocks_.strikes; }
    QString running() const { return running_; }
    QString best() const { return clocks_.best; }
    QString last() const { return clocks_.last; }
    QString everybodysBest() const { return clocks_.everybodysBest; }
    QString ideal() const { return clocks_.ideal; }
    QString session() const { return clocks_.session; }
    QString predicted() const { return predicted_; }
    QString delta() const { return delta_; }
    QVariantMap revs() const { return revs_; }
    QVariantMap bar() const { return bar_; }
    QVariantMap fuel() const { return fuel_; }
    QVariantList flags() const { return flags_; }
    QVariantList sectors() const { return sectors_; }
    QVariantMap flag() const { return flag_; }
    QVariantList tyres() const { return tyres_; }
    QVariantList wheels() const { return wheels_; }
    QVariantMap compound() const { return compound_; }
    QVariantMap forces() const { return forces_; }
    QVariantMap pit() const { return pit_; }
    bool limiter() const { return limiter_; }
    QVariantMap road() const { return road_; }
    QVariantMap damage() const { return damage_; }
    QVariantMap duel() const { return duel_; }
    QVariantMap sides() const { return sides_; }
    QVariantMap force() const { return force_; }
    QVariantMap weather() const { return clocks_.weather; }

signals:
    void orderChanged();
    void nearChanged();
    void lapsChanged();
    void clockChanged();
    void runningChanged();
    void revsChanged();
    void fuelChanged();
    void flagsChanged();
    void tyresChanged();
    void wheelsChanged();
    void pitChanged();
    void roadChanged();
    void damageChanged();
    void duelChanged();
    void sidesChanged();
    void forceChanged();
    void trailChanged();

private:
    enum class Layout { Other, TinyPedal, IrDashies, RaceVision, HeadToHead, Retro, Blocks, GrandPrix };

    void clear();
    void updateLists(const DriveState& car, const About& about);
    QVariantMap rowOf(const hud::ListRow& row, const About& about) const;
    void updateClocks(const DriveState& car, const About& about);
    /// Grand Prix's order
    QVariantList sixOf(const RaceState& race, const About& about) const;
    void updateLaps(const DriveState& car, const About& about);
    void updateRunning(const DriveState& car, const hud::BladeInputs& in);
    void updateFuel(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateTiny(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateRetro(const DriveState& car, const About& about);
    void updateBlocks(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateGrandPrix(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateTyres(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateWheels(const DriveState& car, const About& about);
    void updateDuel(const DriveState& car, const About& about);
    void updateTrail(const DriveState& car, const About& about);
    /// A lap time as the layout writes it
    QString lapTime(std::optional<double> ms) const;

    Layout layout_ = Layout::Other;
    bool leader_ = false;
    int orderLines_ = 9;
    int nearEach_ = 3;
    std::optional<std::uint64_t> run_;
    double peak_ = 0.0;
    bool lowFuel_ = false;
    hud::PedalTrail trail_;
    double trailNow_ = 0.0;
    double trailAt_ = 0.0;

    QVariantList order_;
    QVariantList near_;
    QVariantList laps_;
    struct Clocks {
        QString clock{};
        QVariantMap lap{};
        QVariantMap strikes{};
        QString best{};
        QString last{};
        QVariantMap weather{};
        QString everybodysBest{};
        QString ideal{};
        QString session{};

        bool operator==(const Clocks&) const = default;
    };
    Clocks clocks_;
    QString running_;
    QString delta_;
    QString predicted_;
    QVariantMap bar_;
    QVariantMap revs_;
    QVariantMap fuel_;
    QVariantList flags_;
    QVariantList sectors_;
    QVariantMap flag_;
    QVariantList tyres_;
    QVariantMap compound_;
    QVariantList wheels_;
    QVariantMap forces_;
    QVariantMap pit_;
    bool limiter_ = false;
    QVariantMap road_;
    QVariantMap damage_;
    QVariantMap duel_;
    QVariantMap sides_;
    QVariantMap force_;
};

} // namespace lcd
