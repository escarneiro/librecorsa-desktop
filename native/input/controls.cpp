#include "input/controls.hpp"

#include <algorithm>
#include <array>

namespace lcd {

namespace {

/// Tried with the wheel itself, on Linux. Its driver there orders the axes; other systems may do so
/// differently.
constexpr std::array kWheels{
    // Logitech G29
    WheelLayout{0x046d, 0xc24f, 0, 2, 3, 1, 1.0},
};

double pedal(const InputDevice& device, std::size_t axis, double rest) {
    if (axis >= device.axes.size() || !device.axes[axis].heard)
        return 0.0;
    return std::clamp((rest - device.axes[axis].value) / (2.0 * rest), 0.0, 1.0);
}

} // namespace

const WheelLayout* layoutOf(const InputDevice& device) {
    const auto found = std::ranges::find_if(kWheels, [&](const WheelLayout& w) {
        return w.vendor == device.vendor && w.product == device.product;
    });
    return found != kWheels.end() ? &*found : nullptr;
}

DriverControls readControls(const InputDevice& device, const WheelLayout& layout) {
    DriverControls controls;
    if (layout.steer < device.axes.size() && device.axes[layout.steer].heard)
        controls.steer = device.axes[layout.steer].value;
    controls.throttle = pedal(device, layout.throttle, layout.pedalRest);
    controls.brake = pedal(device, layout.brake, layout.pedalRest);
    controls.clutch = pedal(device, layout.clutch, layout.pedalRest);
    return controls;
}

const InputDevice* chooseDevice(std::span<const InputDevice> devices) {
    for (const InputDevice& d : devices)
        if (layoutOf(d) != nullptr)
            return &d;
    return devices.empty() ? nullptr : &devices.front();
}

} // namespace lcd
