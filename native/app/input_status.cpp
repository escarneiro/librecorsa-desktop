#include "app/input_status.hpp"

#include "input/controls.hpp"

#include <QStringList>
#include <QVariantMap>

namespace lcd {

namespace {

struct Bar {
    QString name;
    bool centred;
    double value;
};

QList<Bar> barsOf(const InputDevice& device) {
    QList<Bar> bars;
    if (const auto controls = readControls(device)) {
        bars = {{"Steering", true, controls->steer},
                {"Throttle", false, controls->throttle},
                {"Brake", false, controls->brake}};
        if (controls->clutch)
            bars.append({"Clutch", false, *controls->clutch});
        if (device.gamepad) {
            // Shown though they do nothing yet, so that all of the gamepad can be tried
            const auto trigger = [&](GamepadAxis axis) {
                return device.axes[static_cast<std::size_t>(axis)].value;
            };
            bars.append({"L2 / LT", false, trigger(GamepadAxis::LeftTrigger)});
            bars.append({"R2 / RT", false, trigger(GamepadAxis::RightTrigger)});
        }
        return bars;
    }
    for (std::size_t i = 0; i < device.axes.size(); i++)
        bars.append({QString("Axis %1").arg(i), true, device.axes[i].heard ? device.axes[i].value : 0.0});
    return bars;
}

} // namespace

void InputStatus::update() {
    const bool cameOrWent = input_.poll();
    QVariantList devices;
    QVariantList states;
    for (const InputDevice& device : input_.all()) {
        QVariantList bars;
        QVariantList values;
        for (const Bar& bar : barsOf(device)) {
            bars.append(QVariantMap{{"name", bar.name}, {"centred", bar.centred}});
            values.append(bar.value);
        }
        QStringList held;
        for (std::size_t i = 0; i < device.buttons.size(); i++)
            if (device.buttons[i])
                held.append(QString::fromStdString(device.buttonNames[i]));
        devices.append(QVariantMap{{"name", QString::fromStdString(device.name)}, {"bars", bars}});
        states.append(QVariantMap{{"values", values}, {"buttons", held.join(", ")}});
    }
    if (cameOrWent) {
        devices_ = devices;
        emit devicesChanged();
    }
    if (states != states_) {
        states_ = states;
        emit statesChanged();
    }
}

} // namespace lcd
