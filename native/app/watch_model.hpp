#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <chrono>

namespace lcd {

class OnlineSession;

/// What somebody sees over a room's race who has no car in it (the web's `WatchHud.tsx`): the order, the car
/// that the camera follows, race control's calls and the result
class WatchModel : public QObject {
    Q_OBJECT
    /// {late (s, 0 for live), racing, lap ("Lap 3/10"), watchers, flag, flagWords, director, final}
    Q_PROPERTY(QVariantMap is READ is NOTIFY changed)
    /// The leader first: {peer, place, number, code, name, colour, gap, tone ("plain", "lost"), pit, owes,
    /// penalty}
    Q_PROPERTY(QVariantList order READ order NOTIFY changed)
    /// Race control's last calls, the newest first: {at, code, text}
    Q_PROPERTY(QVariantList calls READ calls NOTIFY changed)
    /// Once it is final: {place, name, colour, time, penalty}
    Q_PROPERTY(QVariantList result READ result NOTIFY changed)
    /// Whom the camera follows: {peer, name, code, colour, kmh, gear, throttle, brake, pit}, or empty
    Q_PROPERTY(QVariantMap car READ car NOTIFY carChanged)
    /// The camera chooses by itself
    Q_PROPERTY(bool chooses READ chooses NOTIFY carChanged)

public:
    using QObject::QObject;

    /// Once a picture, and with none when nothing is watched
    void update(const OnlineSession* session, std::chrono::steady_clock::time_point now);

    QVariantMap is() const { return is_; }
    QVariantList order() const { return order_; }
    QVariantList calls() const { return calls_; }
    QVariantList result() const { return result_; }
    QVariantMap car() const { return car_; }
    bool chooses() const { return chooses_; }

signals:
    void changed();
    void carChanged();

private:
    void showCar(const OnlineSession& session);
    void showRace(const OnlineSession& session);

    QVariantMap is_;
    QVariantList order_;
    QVariantList calls_;
    QVariantList result_;
    QVariantMap car_;
    bool chooses_ = true;
    std::chrono::steady_clock::time_point shownAt_{};
};

} // namespace lcd
