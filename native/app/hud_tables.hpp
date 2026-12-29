#pragma once

#include "hud/field_rows.hpp"
#include "hud/run_book.hpp"
#include "sim/setup_data.hpp"

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

struct DriveState;
struct RaceDrivers;

/// What the HUD's fuller layouts have in their tables (`hud/field_rows`, `hud/run_book`), for QML: `HudModel`
/// reads it from the car each frame. Rows are plain lists: a layout asks which of them it shows.
class HudTables : public QObject {
    Q_OBJECT
    /// Everybody in the race, the leader first: {position, code, colour, dark (what is written on it),
    /// player, out, disqualified, finished, penalty (s), compound, inPits, stops, toLeader, interval, gap,
    /// ahead, side, change, trend, last, best, fastest, fastestNow} (`hud::FieldRow`)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    /// {kind ("grid", "green", "caution", "blue", "lastLap", "finished", "out"), word}, or empty
    Q_PROPERTY(QVariantMap flag READ flag NOTIFY rowsChanged)
    /// Counts the frames in which cars moved: for the bindings that ask `near`
    Q_PROPERTY(int moves READ moves NOTIFY moved)
    /// The lap's three: {state ("toCome", "running", "done"), time, delta, mark ("best", "pb", "slower" or
    /// empty), colour}
    Q_PROPERTY(QVariantList sectors READ sectors NOTIFY sectorsChanged)
    /// The run's, the newest first: {lap, time, sectors, valid, best}
    Q_PROPERTY(QVariantList laps READ laps NOTIFY lapsChanged)
    /// In kg and laps: {fuel, perLap, laps, toGo, marginLaps, marginKg, used, share (0 to 1), low}; what
    /// isn't known is undefined
    Q_PROPERTY(QVariantMap fuel READ fuel NOTIFY fuelChanged)
    /// The front left first: {temp, outside (°C), strips ({temp, heat, level}), pressure, offset, offsetGood,
    /// brake, glow, life, flat, condition}
    Q_PROPERTY(QVariantList tyres READ tyres NOTIFY tyresChanged)
    /// The working window's ends, "85" and "105°"
    Q_PROPERTY(QStringList window READ window NOTIFY tyresChanged)
    /// The worst that is broken: {words, colour}
    Q_PROPERTY(QVariantMap condition READ condition NOTIFY carChanged)
    /// {overall, front, rear, left, right (0 to 1), corners, flats, out}, zeros for a whole car
    Q_PROPERTY(QVariantMap damage READ damage NOTIFY carChanged)
    /// The dials and the air: {tc, tcCut, abs, bias, migration, map, downforce (kgf), balance (% front), top
    /// (with the unit's name beside it), topUnit}
    Q_PROPERTY(QVariantMap car READ car NOTIFY carChanged)

public:
    explicit HudTables(QObject* parent = nullptr) : QObject(parent) {}

    struct About {
        std::uint64_t runId = 0;
        std::optional<double> fuelPerLap;
        hud::TemperatureUnit temperature = hud::TemperatureUnit::Celsius;
        hud::PressureUnit pressure = hud::PressureUnit::Bar;
        const GarageTuner& tuner;
        double lapLength = 0.0;
        /// A layout with tables is up: else only what a run has to keep goes on
        bool shown = false;
        const RaceDrivers& drivers;
    };
    void update(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void clear();

    // Whom a table of so many lines shows, as places in `rows`: a binding also has to read `rows`
    /// The leader and those round the player
    Q_INVOKABLE QVariantList leaders(int lines) const;
    /// The player in the middle
    Q_INVOKABLE QVariantList around(int lines) const;
    /// Near on the road, the player in the middle: {row, laps ("+1 L" or empty), gap (signed, to the player),
    /// road (the same along the road, a car ahead having the minus)}. A binding has to read `moves`
    Q_INVOKABLE QVariantList near(int lines) const;

    const hud::RunBook& book() const { return book_; }
    QVariantList rows() const { return rows_; }
    int moves() const { return moves_; }
    QVariantMap flag() const { return flag_; }
    QVariantList sectors() const { return sectors_; }
    QVariantList laps() const { return laps_; }
    QVariantMap fuel() const { return fuel_; }
    QVariantList tyres() const { return tyres_; }
    QStringList window() const { return window_; }
    QVariantMap condition() const { return condition_; }
    QVariantMap damage() const { return damage_; }
    QVariantMap car() const { return car_; }

signals:
    void rowsChanged();
    void moved();
    void sectorsChanged();
    void lapsChanged();
    void fuelChanged();
    void tyresChanged();
    void carChanged();

private:
    void updateRows(const RaceState* race, const About& about);
    void updateTyres(const DriveState& car, const About& about);
    void updateCar(const DriveState& car, const hud::BladeInputs& in, const About& about);
    std::size_t playersRow() const;

    hud::RunBook book_;
    /// As last seen, for whom is near on the road
    std::shared_ptr<const RaceState> race_;
    int moves_ = 0;
    double lapLength_ = 0.0;
    std::optional<double> lapTime_;
    std::vector<hud::FieldRow> fieldRows_;
    QVariantList rows_;
    QVariantMap flag_;
    QVariantList sectors_;
    QVariantList laps_;
    QVariantMap fuel_;
    QVariantList tyres_;
    QStringList window_;
    QVariantMap condition_;
    QVariantMap damage_;
    QVariantMap car_;
};

} // namespace lcd
