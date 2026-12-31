#pragma once

#include "app/race_drivers.hpp"
#include "career/driven_round.hpp"
#include "hud/podium_board.hpp"
#include "sim/podium.hpp"
#include "sim/show_cameras.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <optional>

namespace lcd {

struct PlayerSettings;

/// What a race shows when nobody drives: a camera round the car as the grid waits, the first three on the
/// podium, and the car from outside behind the race's result
class RaceShow : public QObject {
    Q_OBJECT
    /// "" for nothing, "waits" for the first three to finish, "cars" with them side by side, "board" with the
    /// podium over the circuit from the air
    Q_PROPERTY(QString podium READ podiumStage NOTIFY podiumChanged)
    /// The first three among the cars: {position, code, colour, player}, the first first
    Q_PROPERTY(QVariantList places READ places NOTIFY podiumChanged)
    /// A driver is RaceDrivers::driver's.
    /// {podium: [{position, ...driver, gap, tone}], rest: as podium, apart, laps, round, fastest: {...driver,
    /// lap}, championship: {scored, place, moved, total}}, empty without it
    Q_PROPERTY(QVariantMap board READ board NOTIFY boardChanged)
    /// Of the board's time, 0 to 1
    Q_PROPERTY(double boardShare READ boardShare NOTIFY boardTimeChanged)

public:
    using QObject::QObject;

    /// Another circuit, which has to last as long
    void setCircuit(const Track& track, Ground& ground);
    /// A new run on it
    void restart();

    struct Frame {
        /// None without one
        std::shared_ptr<const RaceState> race;
        RaceDrivers drivers;
        /// What the race does to the player's championship, in a career's round
        std::optional<career::Championship> career{};
        /// The round it is, in words; "" outside a career
        QString round{};
        /// The race's result is on the screen
        bool result = false;
        /// The show before the round is on, or to come at these lights: no other camera then
        bool preRace = false;
        /// Since the last frame, 0 in a pause
        double seconds = 0.0;
    };
    /// @param frame of a driven car; none while nobody drives
    void update(const std::optional<Frame>& frame, const PlayerSettings& settings);

    /// A key, a button or a click: to what comes next
    Q_INVOKABLE void skip();
    /// The podium has the picture, the keys and the buttons
    bool takesScreen() const { return podium_.shows(); }
    /// The first three's cars are shown in their places, and no others
    const Podium* cars() const { return podium_.shot() ? &podium_ : nullptr; }
    /// Whether the picture is its, and not the driver's
    bool films() const { return films_ != Films::Nothing; }
    /// The camera while it films
    /// @param at the player's car's place (its model's origin) and turn
    /// @param haze AerialTour::view's
    ShowView view(const Vector3& at, const Quaternion& turn, double aspect, double haze);
    /// Of the drive's sound
    double volume() const { return volume_; }

    QString podiumStage() const;
    QVariantList places() const;
    QVariantMap board() const { return shownBoard_; }
    double boardShare() const { return podium_.boardShare(); }

signals:
    void podiumChanged();
    void boardChanged();
    void boardTimeChanged();

private:
    enum class Films { Nothing, Start, Podium, Result };
    void choose(bool result);
    void showBoard();

    Podium podium_;
    StartCamera start_;
    std::optional<double> startShare_;
    ResultsHush hush_;
    double volume_ = 1.0;
    /// Since the result opened (s)
    double resultTime_ = 0.0;
    Films films_ = Films::Nothing;
    Podium::Stage told_ = Podium::Stage::None;
    std::shared_ptr<const RaceState> race_;
    RaceDrivers drivers_;
    std::optional<career::Championship> career_;
    QString round_;
    std::optional<career::Championship> shownCareer_;
    hud::PodiumBoard board_;
    QVariantMap shownBoard_;
};

} // namespace lcd
