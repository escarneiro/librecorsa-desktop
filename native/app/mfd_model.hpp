#pragma once

#include "content/player_settings.hpp"
#include "hud/mfd_sheets.hpp"
#include "hud/pit_sheets.hpp"
#include "input/mfd.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>
#include <functional>
#include <optional>

namespace lcd {

struct DriveState;

/// The in-car menu as Mfd.qml draws it (the web's MultiPageMfd.tsx), and the presets' keys: what a press does
/// to it and to the car's dials. It starts closed, on the tab and sheet last open.
class MfdModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool folded READ folded NOTIFY navChanged)
    /// "car", "pit" or "info"
    Q_PROPERTY(QString tab READ tab NOTIFY navChanged)
    /// "rel", "stnd" or "tyre"
    Q_PROPERTY(QString sheet READ sheet NOTIFY navChanged)
    /// There is a pit lane, so a Pit tab
    Q_PROPERTY(bool hasPit READ hasPit NOTIFY navChanged)
    /// The Pit tab's cursor
    Q_PROPERTY(int pitRow READ pitRow NOTIFY navChanged)
    /// The next stop: {plan, picked (-1 for none), boxing, compound, repair, repairs, stops, damage, foot}
    Q_PROPERTY(QVariantMap pit READ pit NOTIFY pitChanged)
    /// [{name, compound, tyres, repair}]
    Q_PROPERTY(QVariantList plans READ plans NOTIFY pitChanged)
    /// The Car tab's cursor
    Q_PROPERTY(int row READ row NOTIFY navChanged)
    /// The car's dials: [{title, brief, low, high, rare, preset}]
    Q_PROPERTY(QVariantList dials READ dials NOTIFY dialsChanged)
    /// How each is now: [{text, off, active, filled, pieces}]
    Q_PROPERTY(QVariantList values READ values NOTIFY valuesChanged)
    /// The closed menu's line, in parts, and whether it only says that there is nothing
    Q_PROPERTY(QStringList summary READ summary NOTIFY summaryChanged)
    /// {rows: [{lap, time, sectors, valid, best, bestSectors}], best, count}
    Q_PROPERTY(QVariantMap laps READ laps NOTIFY lapsChanged)
    /// {window, heat, tooHot, treadLeft, corners: [...]}, while its sheet is open
    Q_PROPERTY(QVariantMap tyres READ tyres NOTIFY tyresChanged)
    /// For a moment, that a preset was put on or saved: {label, name}, or empty
    Q_PROPERTY(QVariantMap notice READ notice NOTIFY noticeChanged)

public:
    struct Hooks {
        /// Puts dials on the car
        std::function<void(const GarageTuner&)> turn;
        /// Tells the crew
        std::function<void(const PitOrders&)> order;
        std::function<const PlayerSettings&()> settings;
        std::function<void(const PlayerSettings&)> change;
    };
    explicit MfdModel(Hooks hooks);

    /// The settings were read: it opens where it was left
    void start();
    /// They changed, by whomever
    void follow();
    /// The car's dials as they are now; another car's too
    void setTuner(const GarageTuner& tuner);
    /// Each frame of a drive
    /// @param runId, nowMs as HudModel::update's
    void update(const DriveState& car, std::uint64_t runId, double nowMs);
    /// No drive any more
    void hide();

    void press(MfdPress press);
    /// Puts one of the four on
    void choosePreset(std::size_t slot);
    /// The one after that which the car is at, or was last given
    void nextPreset();

    // By the pointer
    Q_INVOKABLE void open(bool open);
    Q_INVOKABLE void showTab(const QString& tab);
    Q_INVOKABLE void showSheet(const QString& sheet);
    Q_INVOKABLE void pointAt(int row);
    Q_INVOKABLE void step(int row, int way);
    Q_INVOKABLE void pointAtPit(int row);
    Q_INVOKABLE void stepPit(int row, int way);
    /// The car's dials as they are now become the preset that they were at
    Q_INVOKABLE void savePreset();

    bool folded() const { return nav_.folded; }
    QString tab() const;
    QString sheet() const;
    bool hasPit() const { return pit_.has_value(); }
    int pitRow() const { return nav_.pitRow; }
    QVariantMap pit() const { return pitShown_; }
    QVariantList plans() const { return plansShown_; }
    int row() const { return nav_.row; }
    QVariantList dials() const { return dialsShown_; }
    QVariantList values() const { return values_; }
    QStringList summary() const { return summary_; }
    QVariantMap laps() const { return laps_; }
    QVariantMap tyres() const { return tyres_; }
    QVariantMap notice() const { return notice_; }

signals:
    void navChanged();
    void dialsChanged();
    void valuesChanged();
    void summaryChanged();
    void lapsChanged();
    void tyresChanged();
    void pitChanged();
    void noticeChanged();

private:
    void go(const MfdNav& nav);
    /// The pointer goes where it points, and the menu stays open
    void point(const MfdNav& nav);
    void turn(int row, int way);
    void turnPit(int row, int way);
    /// The Pit tab only where there is a pit lane
    MfdTab shownTab() const { return nav_.tab == MfdTab::Pit && !pit_ ? MfdTab::Info : nav_.tab; }
    void showPit();
    void say(const char* label, const std::string& name);
    void showValues();
    void showSummary();
    void showLaps();
    void showTyres(const DriveState& car);

    Hooks hooks_;
    MfdNav nav_{.folded = true};
    GarageTuner tuner_{};
    std::vector<CarDial> dials_;
    /// Working now
    bool traction_ = false;
    bool abs_ = false;
    hud::LapHistory history_;
    std::optional<PitReading> pit_;
    /// Told to the crew, but not in what the car says yet; and until when that is waited for
    std::optional<PitOrders> ordered_;
    double orderedUntil_ = 0.0;
    /// Of the last frame, for the closed menu
    std::string tyresLine_;
    double nowMs_ = 0.0;
    /// A press opened it, so it may close by itself, and when
    bool pressOpened_ = false;
    std::optional<double> foldsAt_;
    std::optional<double> noticeEnds_;
    std::optional<std::size_t> lastPreset_;

    QVariantList dialsShown_;
    QVariantList values_;
    QStringList summary_;
    QVariantMap laps_;
    QVariantMap tyres_;
    QVariantMap pitShown_;
    QVariantList plansShown_;
    QVariantMap notice_;
};

} // namespace lcd
