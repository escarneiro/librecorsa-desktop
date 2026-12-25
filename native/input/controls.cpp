#include "input/controls.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>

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

/// SDL's gamepad buttons by the browser's numbers. The triggers, 6 and 7, are axes in SDL.
constexpr std::array<std::optional<PadButton>, kPadButtons> kStandard{
    PadButton::South,        PadButton::East,          PadButton::West,      PadButton::North,
    PadButton::LeftShoulder, PadButton::RightShoulder, std::nullopt,         std::nullopt,
    PadButton::Back,         PadButton::Start,         PadButton::LeftStick, PadButton::RightStick,
    PadButton::DpadUp,       PadButton::DpadDown,      PadButton::DpadLeft,  PadButton::DpadRight,
    PadButton::Guide};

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

std::optional<WheelReading> readWheel(const std::vector<InputDevice>& devices) {
    for (const InputDevice& device : devices) {
        const WheelLayout* layout = layoutOf(device);
        if (layout == nullptr)
            continue;
        // As WheelReading has them, resting at 1
        const auto pedal = [&](std::size_t axis) {
            return heardValue(device, axis, layout->pedalRest) * layout->pedalRest;
        };
        return WheelReading{.device = device.id,
                            .steer = heardValue(device, layout->steer, 0.0),
                            .throttle = pedal(layout->throttle),
                            .brake = pedal(layout->brake),
                            .clutch = pedal(layout->clutch),
                            .rotation = device.rotation};
    }
    return std::nullopt;
}

std::optional<PadReading> readPad(const std::vector<InputDevice>& devices) {
    for (const InputDevice& device : devices) {
        if (!isPad(device))
            continue;
        const auto value = [&](GamepadAxis axis) {
            return heardValue(device, static_cast<std::size_t>(axis), 0.0);
        };
        PadReading out{.leftX = value(GamepadAxis::LeftX),
                       .leftY = value(GamepadAxis::LeftY),
                       .rightX = value(GamepadAxis::RightX),
                       .rightY = value(GamepadAxis::RightY),
                       .leftTrigger = value(GamepadAxis::LeftTrigger),
                       .rightTrigger = value(GamepadAxis::RightTrigger),
                       .buttons = {}};
        for (std::size_t i = 0; i < kPadButtons; i++)
            if (kStandard[i]) {
                const auto button = static_cast<std::size_t>(*kStandard[i]);
                out.buttons[i] = button < device.buttons.size() && device.buttons[button];
            }
        out.buttons[kLeftTriggerButton] = out.leftTrigger > kTriggerPressed;
        out.buttons[kRightTriggerButton] = out.rightTrigger > kTriggerPressed;
        return out;
    }
    return std::nullopt;
}

bool isPad(const InputDevice& device) {
    return device.gamepad && layoutOf(device) == nullptr;
}

bool drivesWheel(const InputDevice& device, std::size_t axis) {
    const WheelLayout* layout = layoutOf(device);
    return layout != nullptr && (axis == layout->steer || axis == layout->throttle || axis == layout->brake ||
                                 axis == layout->clutch);
}

std::string deviceKey(const InputDevice& device) {
    return std::format("{:04x}:{:04x}", device.vendor, device.product);
}

DeviceButtons readButtons(const std::vector<InputDevice>& devices, const WheelButtons& buttons,
                          const std::optional<WheelAxis>& lever) {
    DeviceButtons out;
    for (const InputDevice& device : devices) {
        if (isPad(device))
            continue;
        const std::string key = deviceKey(device);
        for (std::size_t i = 0; i < kPadActions; i++) {
            const auto& bound = buttons[i];
            if (!bound || bound->device != key)
                continue;
            const auto number =
                static_cast<std::size_t>(std::max(0, bound->button >= 0 ? bound->button : bound->hat));
            if (bound->button >= 0
                    ? number < device.buttons.size() && device.buttons[number]
                    : number < device.hats.size() && (device.hats[number] & bound->direction) != 0)
                out.held.set(i);
        }
        if (lever && lever->device == key)
            out.lever = std::max(
                out.lever, pedalValue(heardValue(device, static_cast<std::size_t>(lever->axis), lever->idle),
                                      {lever->idle, lever->full}));
        if (const auto menu = menuButtonsOf(device))
            for (std::size_t i = 0; i < kMenuButtons; i++)
                out.menu[i] = out.menu[i] || (*menu)[i];
    }
    return out;
}

bool steeringHeard(const InputDevice& device) {
    const WheelLayout* layout = layoutOf(device);
    const std::size_t axis = layout != nullptr ? layout->steer : static_cast<std::size_t>(GamepadAxis::LeftX);
    return axis < device.axes.size() && device.axes[axis].heard;
}

} // namespace lcd
