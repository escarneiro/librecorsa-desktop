#pragma once

#include "hud/blade.hpp"
#include "sim/lap_delta.hpp"

#include <QColor>
#include <QObject>
#include <QString>
#include <QVariantList>

#include <array>
#include <cstdint>
#include <optional>

namespace lcd {

struct DriveState;

/// The HUD as Hud.qml draws it: the web version's default layout (`hud/blade`), read from the car each frame, and
/// the delta to the best lap kept here (`LapDeltaTracker`, out-laps left out as the web's HUD leaves them).
/// Colours are the web's palette (`globals.css`).
class HudModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    Q_PROPERTY(QString speed READ speed NOTIFY changed)
    Q_PROPERTY(QString speedUnit READ speedUnit NOTIFY changed)
    Q_PROPERTY(QString gear READ gear NOTIFY changed)
    Q_PROPERTY(bool shift READ shift NOTIFY changed)
    /// The rev lights from the end in: each lit one's colour, or transparent
    Q_PROPERTY(QVariantList leds READ leds NOTIFY changed)
    Q_PROPERTY(QString delta READ delta NOTIFY changed)
    Q_PROPERTY(QColor deltaColor READ deltaColor NOTIFY changed)
    Q_PROPERTY(double deltaBar READ deltaBar NOTIFY changed)
    Q_PROPERTY(bool deltaGaining READ deltaGaining NOTIFY changed)
    Q_PROPERTY(QString rpm READ rpm NOTIFY changed)
    Q_PROPERTY(double rpmBar READ rpmBar NOTIFY changed)
    Q_PROPERTY(QColor rpmColor READ rpmColor NOTIFY changed)
    Q_PROPERTY(QString lapClock READ lapClock NOTIFY changed)
    Q_PROPERTY(bool lapInvalid READ lapInvalid NOTIFY changed)
    /// The clock's tag, upper case, and its colour
    Q_PROPERTY(QString tag READ tag NOTIFY changed)
    Q_PROPERTY(QColor tagColor READ tagColor NOTIFY changed)
    Q_PROPERTY(QString last READ last NOTIFY changed)
    Q_PROPERTY(bool lastInvalid READ lastInvalid NOTIFY changed)
    Q_PROPERTY(bool lastMark READ lastMark NOTIFY changed)
    Q_PROPERTY(QString best READ best NOTIFY changed)
    Q_PROPERTY(QColor bestColor READ bestColor NOTIFY changed)
    Q_PROPERTY(QString optimal READ optimal NOTIFY changed)
    Q_PROPERTY(QColor optimalColor READ optimalColor NOTIFY changed)
    Q_PROPERTY(QString predicted READ predicted NOTIFY changed)
    Q_PROPERTY(QColor predictedColor READ predictedColor NOTIFY changed)
    /// 1 up (gaining), -1 down, 0 none
    Q_PROPERTY(int predictedTrend READ predictedTrend NOTIFY changed)

public:
    /// @param trackLengthM the circuit's, for the delta's traces
    /// @param revRange the car's rev lights: first and all lit (`CarData::revLights`)
    HudModel(double trackLengthM, std::array<double, 2> revRange, QObject* parent = nullptr);

    /// A frame of the driven car: the delta's trace goes on, and the readings change when anything shown does
    /// @param runId changes with each restart, as the web's: the lap under way starts over, the best one stays
    void update(const DriveState& car, std::uint64_t runId);
    /// The speed's unit, from the next frame
    void setUnit(hud::SpeedUnit unit) { unit_ = unit; }
    /// No car driven: the HUD goes
    void hide();
    /// Another car: its laps aren't comparable with the last one's
    void forgetBest() { tracker_.reset(); }
    /// Another car or circuit: their rev lights and lap, and nothing kept of the last
    void setContent(double trackLengthM, std::array<double, 2> revRange) {
        revRange_ = revRange;
        tracker_ = LapDeltaTracker(trackLengthM);
        hide();
    }

    /// The palette's colour for a meaning
    static QColor colour(hud::Tone tone);

    bool shown() const { return shown_; }
    QString speed() const { return text(r_.speed); }
    QString speedUnit() const { return text(r_.speedUnit); }
    QString gear() const { return text(r_.gear); }
    bool shift() const { return r_.shift; }
    QVariantList leds() const;
    QString delta() const { return text(r_.delta); }
    QColor deltaColor() const { return colour(r_.deltaTone); }
    double deltaBar() const { return r_.deltaBar; }
    bool deltaGaining() const { return r_.deltaGaining; }
    QString rpm() const { return text(r_.rpm); }
    double rpmBar() const { return r_.rpmBar; }
    QColor rpmColor() const { return colour(r_.rpmTone); }
    QString lapClock() const { return text(r_.lapClock); }
    bool lapInvalid() const { return r_.lapInvalid; }
    QString tag() const;
    QColor tagColor() const;
    QString last() const { return text(r_.last); }
    bool lastInvalid() const { return r_.lastInvalid; }
    bool lastMark() const { return r_.lastMark; }
    QString best() const { return text(r_.best); }
    QColor bestColor() const { return colour(r_.bestTone); }
    QString optimal() const { return text(r_.optimal); }
    QColor optimalColor() const { return colour(r_.optimalKnown ? hud::Tone::Chalk : hud::Tone::Slate); }
    QString predicted() const { return text(r_.predicted); }
    QColor predictedColor() const { return colour(r_.predictedTone); }
    int predictedTrend() const { return r_.predictedTrend; }

signals:
    void changed();

private:
    static QString text(const std::string& s) { return QString::fromStdString(s); }

    std::array<double, 2> revRange_;
    hud::SpeedUnit unit_ = hud::SpeedUnit::Kmh;
    LapDeltaTracker tracker_;
    hud::BladeReadings r_;
    bool shown_ = false;
};

} // namespace lcd
