#pragma once

#include "input/devices.hpp"

#include <QObject>
#include <QVariantList>

namespace lcd {

/// What the plugged-in wheels and gamepads say, for the interface to show
class InputStatus : public QObject {
    Q_OBJECT
    /// For each device {name, bars: [{name, centred}]}. A centred bar's middle is its rest.
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    /// For each device, in the same order, {values, buttons}: a number for each bar, from -1 for centred ones
    /// and from 0 for others, up to 1; and the names of the buttons held
    Q_PROPERTY(QVariantList states READ states NOTIFY statesChanged)

public:
    /// Reads the devices. Tells the interface only what changed, as each change draws it again.
    void update();

    const std::vector<InputDevice>& all() const { return input_.all(); }
    QVariantList devices() const { return devices_; }
    QVariantList states() const { return states_; }

signals:
    void devicesChanged();
    void statesChanged();

private:
    InputDevices input_;
    QVariantList devices_;
    QVariantList states_;
};

} // namespace lcd
