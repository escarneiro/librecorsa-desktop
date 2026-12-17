#include "input/controls.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace lcd {

namespace {

/// Which axis of a wheel is what, as SDL counts them
struct WheelLayout {
    std::uint16_t vendor;
    std::uint16_t product;
    std::size_t steer;
    std::size_t throttle;
    std::size_t brake;
    std::size_t clutch;
    /// An axis' value with the pedal released; the other end is fully down
    double pedalRest;
};

/// Tried with the wheel itself, on Linux. Its driver there orders the axes; other systems may do so
/// differently.
constexpr std::array kWheels{
    // Logitech G29
    WheelLayout{0x046d, 0xc24f, 0, 2, 3, 1, 1.0},
};

double heardValue(const InputDevice& device, std::size_t axis, double otherwise) {
    return axis < device.axes.size() && device.axes[axis].heard ? device.axes[axis].value : otherwise;
}

DriverControls readWheel(const InputDevice& device, const WheelLayout& layout) {
    const auto pedal = [&](std::size_t axis) {
        const double rest = layout.pedalRest;
        return std::clamp((rest - heardValue(device, axis, rest)) / (2.0 * rest), 0.0, 1.0);
    };
    return {heardValue(device, layout.steer, 0.0), pedal(layout.throttle), pedal(layout.brake),
            pedal(layout.clutch)};
}

DriverControls readGamepad(const InputDevice& device) {
    const auto value = [&](GamepadAxis axis) {
        return heardValue(device, static_cast<std::size_t>(axis), 0.0);
    };
    // Up is negative
    const double pedals = value(GamepadAxis::RightY);
    return {value(GamepadAxis::LeftX), std::max(0.0, -pedals), std::max(0.0, pedals), std::nullopt};
}

const WheelLayout* layoutOf(const InputDevice& device) {
    const auto found = std::ranges::find_if(kWheels, [&](const WheelLayout& w) {
        return w.vendor == device.vendor && w.product == device.product;
    });
    return found != kWheels.end() ? &*found : nullptr;
}

} // namespace

std::optional<DriverControls> readControls(const InputDevice& device) {
    if (const WheelLayout* layout = layoutOf(device))
        return readWheel(device, *layout);
    if (device.gamepad)
        return readGamepad(device);
    return std::nullopt;
}

std::optional<PadReading> readPad(const std::vector<InputDevice>& devices) {
    // As SDL numbers a gamepad's buttons: the bottom one and the left one of the four
    constexpr std::size_t kSouth = 0;
    constexpr std::size_t kWest = 2;
    for (const InputDevice& device : devices) {
        if (!device.gamepad || layoutOf(device) != nullptr)
            continue;
        const auto value = [&](GamepadAxis axis) {
            return heardValue(device, static_cast<std::size_t>(axis), 0.0);
        };
        const auto held = [&](std::size_t button) {
            return button < device.buttons.size() && device.buttons[button];
        };
        return PadReading{.stickX = value(GamepadAxis::LeftX),
                          .rightY = value(GamepadAxis::RightY),
                          .leftTrigger = value(GamepadAxis::LeftTrigger),
                          .rightTrigger = value(GamepadAxis::RightTrigger),
                          .shiftUp = held(kSouth),
                          .shiftDown = held(kWest)};
    }
    return std::nullopt;
}

bool steeringHeard(const InputDevice& device) {
    const WheelLayout* layout = layoutOf(device);
    const std::size_t axis = layout != nullptr ? layout->steer : static_cast<std::size_t>(GamepadAxis::LeftX);
    return axis < device.axes.size() && device.axes[axis].heard;
}

} // namespace lcd
