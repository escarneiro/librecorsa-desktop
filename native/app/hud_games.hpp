#pragma once

#include "audio/car_sound.hpp"
#include "content/player_settings.hpp"
#include "hud/acc_like.hpp"
#include "hud/cars_about.hpp"
#include "hud/gt_like.hpp"

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace lcd {

struct DriveState;
struct RaceDrivers;

/// What the HUD's GT-Like, F1-Like and ACC-Like layouts show beside the tables (`hud/gt_like`,
/// `hud/acc_like`), for QML: `HudModel` reads it from the car each frame, while one of them is up.
class HudGames : public QObject {
    Q_OBJECT
    /// A car in the blind spot: {left, right}, each 0 to 3
    Q_PROPERTY(QVariantMap blind READ blind NOTIFY blindChanged)
    /// GT-Like's running order: {row (in `HudTables::rows`, -1 for the break), gap (to the player; of its
    /// own, to the leader), ahead, bar (0 to 1), trend ("closing", "opening", "steady" or empty), good}
    Q_PROPERTY(QVariantList order READ order NOTIFY orderChanged)
    /// The sector or lap just driven: {id, sector (0 for the lap), time, gap, better, mark ("best", "pb",
    /// "slower"), colour}, or empty
    Q_PROPERTY(QVariantMap timing READ timing NOTIFY timingChanged)
    /// The car just passed: {id, code, colour}, or empty
    Q_PROPERTY(QVariantMap overtake READ overtake NOTIFY overtakeChanged)
    /// The start's ring: {kind ("wait", "lights", "rolling", "go"), ticks, full, number (-1 for none)}, or
    /// empty
    Q_PROPERTY(QVariantMap countdown READ countdown NOTIFY countdownChanged)
    /// In the pit lane: {over, limiter, speed, limit, unit, bar, box, place, works, done, compound, name,
    /// repairs, seconds, exact}, or empty
    Q_PROPERTY(QVariantMap pit READ pit NOTIFY pitChanged)
    /// The car's round rev counter: {round (by its class), top, step, red (rpm), marks ({at, text})}
    Q_PROPERTY(QVariantMap dial READ dial NOTIFY dialChanged)
    /// The corner ahead's gear, 0 for none
    Q_PROPERTY(int hint READ hint NOTIFY cornerChanged)
    /// The braking point has come
    Q_PROPERTY(bool brakeNow READ brakeNow NOTIFY cornerChanged)
    /// Each "off", "on", "working" or "warning": {abs, tc, steer, limiter, engine, damage, rain}, and
    /// `device`, what the player drives with ("keyboard", "controller", "wheel" or empty)
    Q_PROPERTY(QVariantMap lamps READ lamps NOTIFY lampsChanged)
    /// Over the air's own pressure: {bar, text}, or empty for an engine without a turbo
    Q_PROPERTY(QVariantMap boost READ boost NOTIFY boostChanged)
    /// Each tyre's tread by its strips, left to right as seen from behind (% left)
    Q_PROPERTY(QVariantList tread READ tread NOTIFY treadChanged)
    /// The session's own time, "12:05", and of a race over a time what is left, or empty; and of the race so
    /// much is done, 0 to 1, or -1
    Q_PROPERTY(QString time READ time NOTIFY timeChanged)
    Q_PROPERTY(QString timeLeft READ timeLeft NOTIFY timeChanged)
    Q_PROPERTY(double done READ done NOTIFY timeChanged)
    /// The last minute of qualifying
    Q_PROPERTY(bool timeShort READ timeShort NOTIFY timeChanged)
    /// The weather's icon: "weatherClear"...
    Q_PROPERTY(QString weather READ weather NOTIFY timeChanged)
    /// Laps driven, and those left of a race over laps, or -1; the lap that the player is in
    Q_PROPERTY(int laps READ laps NOTIFY timeChanged)
    Q_PROPERTY(int lapsLeft READ lapsLeft NOTIFY timeChanged)
    Q_PROPERTY(int lap READ lap NOTIFY timeChanged)

    /// ACC-Like's list: {used, code, colour, player, position, gap, tone (1 good, -1 bad), laps, inPits}
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    /// Its banner: {tone ("info", "caution", "loss", "gain", "neutral"), icon, flag, tag, text, detail,
    /// number, numberTone, filled, of, points, bar (-1 for none), waiting}, or empty
    Q_PROPERTY(QVariantMap banner READ banner NOTIFY bannerChanged)
    /// Its tyres' colours: {bands, tyre, brake, pressure, wear, worn}, each "cold", "right", "warm" or "hot";
    /// brakeShare (0 to 1) and tread (%)
    Q_PROPERTY(QVariantList bands READ bands NOTIFY bandsChanged)
    /// {laps, margin, low}; what isn't known is undefined
    Q_PROPERTY(QVariantMap fuel READ fuel NOTIFY fuelChanged)

public:
    explicit HudGames(QObject* parent = nullptr) : QObject(parent) {}

    /// "touring", "formula" or "gt-sim"; any other shows nothing of this
    void setLayout(const std::string& layout);
    /// @param leader the order's gaps are to the leader
    void setSettings(const GtLikeSettings& gt, const AccLikeSettings& acc, bool leader);
    /// "road", "gt3"...
    void setCarClass(const std::string& carClass);
    /// "keyboard", "controller", "wheel" or empty
    void setDevice(const QString& device) { device_ = device; }
    /// What the pit limiter's key is called, or empty
    void setLimiterKey(const std::string& name) { limiterKey_ = name; }
    /// The lap's guide for braking where the car is, from the last frame
    /// Each car's connection in steps by its number, 0 while it is measured, -1 where there is none
    void setConnections(std::vector<int> steps) { connections_ = std::move(steps); }
    void setCorner(const hud::CornerCall& corner) { corner_ = corner; }
    /// One of them needs it
    bool wantsCorner() const { return layout_ == Layout::Gt || layout_ == Layout::Formula; }
    /// The sheet of the cars about in the in-car menu
    bool wantsRadarSheet() const { return layout_ == Layout::Gt && gt_.mfdRadar; }

    struct About {
        std::uint64_t runId = 0;
        double nowMs = 0.0;
        /// The lap as the HUD counts it, from 1, and the run's own time (s)
        int lap = 1;
        double seconds = 0.0;
        double lapLength = 0.0;
        std::optional<double> fuelPerLap;
        const RaceDrivers& drivers;
        /// About the player's car
        const hud::Radar& radar;
    };
    void update(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void clear();
    /// The tone that the last frame asks for
    std::optional<RaceCue> cue() const { return cue_; }

    // Where ACC-Like's parts fit (`hud/acc_like`)
    Q_INVOKABLE double fitOf(double size, double width, double height, bool force) const;
    Q_INVOKABLE double topEnd() const;
    /// px, -1 where the radar can stay in the middle
    Q_INVOKABLE double radarLift(double width, double rowScale, double radarScale) const;
    /// Where the blind spot's arcs find room at a side: {top, height}, or empty
    /// @param boxes the panels, as rectangles
    Q_INVOKABLE QVariantMap arcBand(const QVariantList& boxes, double from, double to, double screen,
                                    double want) const;

    QVariantMap blind() const { return blind_; }
    QVariantList order() const { return order_; }
    QVariantMap timing() const { return timing_; }
    QVariantMap overtake() const { return overtake_; }
    QVariantMap countdown() const { return countdown_; }
    QVariantMap pit() const { return pit_; }
    QVariantMap dial() const { return dial_; }
    int hint() const { return hint_; }
    bool brakeNow() const { return brakeNow_; }
    QVariantMap lamps() const { return lamps_; }
    QVariantMap boost() const { return boost_; }
    QVariantList tread() const { return tread_; }
    QString time() const { return clocks_.time; }
    QString timeLeft() const { return clocks_.left; }
    double done() const { return clocks_.done; }
    bool timeShort() const { return clocks_.timeShort; }
    QString weather() const { return clocks_.weather; }
    int laps() const { return clocks_.laps; }
    int lapsLeft() const { return clocks_.lapsLeft; }
    int lap() const { return clocks_.lap; }
    QVariantList list() const { return list_; }
    QVariantMap banner() const { return banner_; }
    QVariantList bands() const { return bands_; }
    QVariantMap fuel() const { return fuel_; }

signals:
    void blindChanged();
    void orderChanged();
    void timingChanged();
    void overtakeChanged();
    void countdownChanged();
    void pitChanged();
    void dialChanged();
    void cornerChanged();
    void lampsChanged();
    void boostChanged();
    void treadChanged();
    void timeChanged();
    void listChanged();
    void bannerChanged();
    void bandsChanged();
    void fuelChanged();

private:
    enum class Layout { Other, Gt, Formula, Acc };
    /// Each: what is kept is given up for `now`, and said so if it is another
    void updateGt(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateOrder(const RaceState* race, const About& about);
    void updateStart(const RaceState* race, const About& about);
    void updatePit(const DriveState& car, const hud::BladeInputs& in);
    void updateLamps(const DriveState& car, const hud::BladeInputs& in);
    void updateBoost(const DriveState& car);
    void updateCorner(const DriveState& car, const hud::BladeInputs& in);
    void updateDial(double red);
    void updateClocks(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateAcc(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateList(const DriveState& car, const About& about);
    void updateBanner(const DriveState& car, const hud::BladeInputs& in, const About& about);
    void updateTread(const DriveState& car);
    void updateBands(const DriveState& car);
    /// A new run, or another layout: nothing of the last one is known
    void forgetRun();

    Layout layout_ = Layout::Other;
    GtLikeSettings gt_;
    AccLikeSettings acc_;
    bool leader_ = false;
    std::string carClass_;
    QString device_;
    std::string limiterKey_;
    hud::CornerCall corner_;
    std::optional<RaceCue> cue_;
    std::optional<std::uint64_t> run_;

    hud::LapGapTrends trends_;
    hud::Overtakes overtakes_;
    hud::TimingEvents events_;
    std::uint64_t chimed_ = 0;
    /// The start is still to come, and when it was over
    bool starting_ = false;
    std::optional<double> wentAt_;
    std::optional<hud::Countdown> ring_;
    hud::GearHint gears_;
    bool turbo_ = false;
    double red_ = 0.0;
    hud::GapRates rates_;
    hud::BannerQueue queue_;
    std::shared_ptr<const LimitsCall> decision_;
    std::uint64_t decisions_ = 0;

    QVariantMap blind_;
    QVariantList order_;
    std::vector<int> connections_;
    QVariantMap timing_;
    QVariantMap overtake_;
    QVariantMap countdown_;
    QVariantMap pit_;
    QVariantMap dial_;
    int hint_ = 0;
    bool brakeNow_ = false;
    QVariantMap lamps_;
    QVariantMap boost_;
    QVariantList tread_;
    struct Clocks {
        QString time{};
        QString left{};
        bool timeShort = false;
        QString weather{};
        double done = -1.0;
        int laps = 0;
        int lapsLeft = -1;
        int lap = 1;

        bool operator==(const Clocks&) const = default;
    };
    Clocks clocks_;
    /// What a race over a time began with (s)
    double raceTime_ = 0.0;
    QVariantList list_;
    QVariantMap banner_;
    QVariantList bands_;
    QVariantMap fuel_;
};

} // namespace lcd
