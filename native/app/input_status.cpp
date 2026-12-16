#include "app/input_status.hpp"

#include "input/controls.hpp"

namespace lcd {

void InputStatus::update() {
    const bool cameOrWent = input_.poll();
    const InputDevice* device = chooseDevice(input_.all());
    const WheelLayout* layout = device != nullptr ? layoutOf(*device) : nullptr;

    QList<double> values;
    QString buttons;
    if (layout != nullptr) {
        const DriverControls c = readControls(*device, *layout);
        values = {c.steer, c.throttle, c.brake, c.clutch};
    } else if (device != nullptr) {
        for (const InputAxis& axis : device->axes)
            values.append(axis.heard ? axis.value : 0.0);
    }
    if (device != nullptr)
        for (std::size_t i = 0; i < device->buttons.size(); i++)
            if (device->buttons[i])
                buttons += QString(" %1").arg(i);

    if (cameOrWent) {
        devices_.clear();
        for (const InputDevice& d : input_.all())
            devices_.append(QString::fromStdString(d.name));
        barNames_.clear();
        barCentred_.clear();
        if (layout != nullptr) {
            barNames_ = {"Steering", "Throttle", "Brake", "Clutch"};
            barCentred_ = {true, false, false, false};
        } else {
            for (qsizetype i = 0; i < values.size(); i++) {
                barNames_.append(QString("Axis %1").arg(i));
                barCentred_.append(true);
            }
        }
        barValues_ = values;
        emit devicesChanged();
        emit valuesChanged();
    }
    if (values != barValues_ || buttons != buttons_) {
        barValues_ = values;
        buttons_ = buttons;
        emit valuesChanged();
    }
}

} // namespace lcd
