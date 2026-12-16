#pragma once

#include "input/devices.hpp"

#include <QList>
#include <QObject>
#include <QStringList>

namespace lcd {

/// What the plugged-in wheel or gamepad says, for the interface to show
class InputStatus : public QObject {
    Q_OBJECT
    /// Names of all devices
    Q_PROPERTY(QStringList devices READ devices NOTIFY devicesChanged)
    /// Of the one to drive with: a name for each bar, and whether its middle is its rest
    Q_PROPERTY(QStringList barNames READ barNames NOTIFY devicesChanged)
    Q_PROPERTY(QList<bool> barCentred READ barCentred NOTIFY devicesChanged)
    /// -1 to 1 for centred bars, 0 to 1 for others
    Q_PROPERTY(QList<double> barValues READ barValues NOTIFY valuesChanged)
    Q_PROPERTY(QString buttons READ buttons NOTIFY valuesChanged)

public:
    /// Reads the devices. Tells the interface only what changed, as each change draws it again.
    void update();

    QStringList devices() const { return devices_; }
    QStringList barNames() const { return barNames_; }
    QList<bool> barCentred() const { return barCentred_; }
    QList<double> barValues() const { return barValues_; }
    QString buttons() const { return buttons_; }

signals:
    void devicesChanged();
    void valuesChanged();

private:
    InputDevices input_;
    QStringList devices_;
    QStringList barNames_;
    QList<bool> barCentred_;
    QList<double> barValues_;
    QString buttons_;
};

} // namespace lcd
