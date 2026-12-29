#pragma once

#include "hud/lap_telemetry.hpp"
#include "sim/lap_analysis.hpp"
#include "sim/track_data.hpp"

#include <QObject>
#include <QVariantMap>

#include <optional>
#include <vector>

namespace lcd {

/// The lap telemetry page: two of the player's laps on this circuit, against each other. In QML as
/// `scene.telemetry`.
class TelemetryModel : public QObject {
    Q_OBJECT
    /// Laps to choose from: [{id, label}], the best first
    Q_PROPERTY(QVariantList laps READ laps NOTIFY changed)
    /// The ids of the two
    Q_PROPERTY(QString reference READ reference WRITE setReference NOTIFY changed)
    Q_PROPERTY(QString compared READ compared WRITE setCompared NOTIFY changed)
    /// `hud::TelemetryPage`, without the lines: {delta, good, times, channels: [{title, unit, ticks: [{y,
    /// label}], inks}], foot, mapHeight, start, sectors: [{name, time, delta, ink}], remarks: [{title,
    /// detail}]}; empty with no lap to show
    Q_PROPERTY(QVariantMap page READ page NOTIFY changed)
    /// The place looked at, from 0 to `lastPlace`; -1 for none
    Q_PROPERTY(int cursor READ cursor WRITE setCursor NOTIFY cursorChanged)
    Q_PROPERTY(int lastPlace READ lastPlace NOTIFY changed)
    /// {x, place, delta, values: [[reference, compared]], map}; empty for none
    Q_PROPERTY(QVariantMap at READ at NOTIFY cursorChanged)

public:
    using QObject::QObject;

    struct Laps {
        /// The newest first
        std::vector<SessionLap> session{};
        std::optional<LapRecording> best{};
        std::optional<LapRecording> latest{};
        std::vector<Turn> turns{};
        std::optional<std::array<double, 2>> splits{};
        hud::SpeedUnit unit = hud::SpeedUnit::Kmh;
    };
    /// The page opens with these: the best against the newest
    void open(Laps laps);
    /// The laps are let go
    Q_INVOKABLE void close();

    QVariantList laps() const;
    QString reference() const { return QString::fromStdString(reference_); }
    QString compared() const { return QString::fromStdString(compared_); }
    void setReference(const QString& id);
    void setCompared(const QString& id);
    QVariantMap page() const;
    int cursor() const { return cursor_; }
    void setCursor(int place);
    int lastPlace() const { return static_cast<int>(analysis_.points.size()) - 1; }
    QVariantMap at() const;
    /// Across the channels, on their drawing's scale
    Q_INVOKABLE int placeAt(double x) const;

    /// None with no lap to show
    const std::optional<hud::TelemetryPage>& drawing() const { return page_; }

signals:
    void changed();
    void cursorChanged();

private:
    void compare();

    Laps laps_;
    /// Points into `laps_`
    LapChoices choices_;
    std::string reference_;
    std::string compared_;
    LapAnalysis analysis_;
    std::optional<hud::TelemetryPage> page_;
    int cursor_ = -1;
};

} // namespace lcd
