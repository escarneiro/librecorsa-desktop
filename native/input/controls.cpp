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

DriverControls readKnown(const InputDevice& device, const WheelLayout& layout) {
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

/// The device that the settings call this, unless it is a gamepad
const InputDevice* plugged(const std::vector<InputDevice>& devices, const std::string& key) {
    const auto found =
        std::ranges::find_if(devices, [&](const InputDevice& d) { return !isPad(d) && deviceKey(d) == key; });
    return found != devices.end() ? &*found : nullptr;
}

/// The first wheel we know that is plugged in
struct Known {
    const InputDevice* device = nullptr;
    const WheelLayout* layout = nullptr;

    /// This axis of it isn't another part by the player's own word
    bool has(std::size_t axis, const WheelAxes& own) const {
        const std::string key = deviceKey(*device);
        const auto is = [&](const std::string& other, int number) {
            return other == key && static_cast<std::size_t>(number) == axis;
        };
        return !(own.steer && is(own.steer->device, own.steer->axis)) &&
               std::ranges::none_of(std::array{&own.throttle, &own.brake, &own.clutch, &own.handbrake},
                                    [&](const std::optional<WheelAxis>* part) {
                                        return *part && is((*part)->device, (*part)->axis);
                                    });
    }
};
Known knownWheel(const std::vector<InputDevice>& devices) {
    for (const InputDevice& device : devices)
        if (const WheelLayout* layout = layoutOf(device))
            return {&device, layout};
    return {};
}

} // namespace

std::optional<DriverControls> readControls(const InputDevice& device) {
    if (const WheelLayout* layout = layoutOf(device))
        return readKnown(device, *layout);
    if (device.gamepad)
        return readGamepad(device);
    return std::nullopt;
}

std::optional<WheelReading> readWheel(const std::vector<InputDevice>& devices, const WheelAxes& own) {
    const Known known = knownWheel(devices);
    WheelReading out;
    const InputDevice* rim = nullptr;
    std::size_t rimAxis = 0;
    if (const InputDevice* device = own.steer ? plugged(devices, own.steer->device) : nullptr) {
        rim = device;
        rimAxis = static_cast<std::size_t>(own.steer->axis);
        out.steerAxis = {.center = own.steer->center, .invert = own.steer->invert};
    } else if (known.layout && known.has(known.layout->steer, own)) {
        rim = known.device;
        rimAxis = known.layout->steer;
    } else {
        return std::nullopt;
    }
    out.device = rim->id;
    out.rotation = rim->rotation;
    out.steer = heardValue(*rim, rimAxis, out.steerAxis.center);
    out.steerHeard = rimAxis < rim->axes.size() && rim->axes[rimAxis].heard;

    /// Nothing where there is none
    const auto pedal = [&](const std::optional<WheelAxis>& mine, std::size_t WheelLayout::* usual,
                           PedalAxis& ends) -> std::optional<double> {
        if (const InputDevice* device = mine ? plugged(devices, mine->device) : nullptr) {
            ends = {.idle = mine->idle, .full = mine->full};
            return heardValue(*device, static_cast<std::size_t>(mine->axis), mine->idle);
        }
        if (known.layout == nullptr || !known.has(known.layout->*usual, own))
            return std::nullopt;
        ends = {.idle = known.layout->pedalRest, .full = -known.layout->pedalRest};
        return heardValue(*known.device, known.layout->*usual, ends.idle);
    };
    out.throttle =
        pedal(own.throttle, &WheelLayout::throttle, out.throttleAxis).value_or(out.throttleAxis.idle);
    out.brake = pedal(own.brake, &WheelLayout::brake, out.brakeAxis).value_or(out.brakeAxis.idle);
    out.clutch = pedal(own.clutch, &WheelLayout::clutch, out.clutchAxis);
    out.ownClutch = own.clutch && plugged(devices, own.clutch->device) != nullptr;
    return out;
}

std::optional<WheelPlace> placeOf(WheelPart part, const std::vector<InputDevice>& devices,
                                  const WheelAxes& own) {
    const auto mine = [&](const std::string& key, int axis) {
        const InputDevice* device = plugged(devices, key);
        return WheelPlace{.name = device != nullptr ? device->name : "", .axis = axis, .own = true};
    };
    if (part == WheelPart::Steer && own.steer)
        return mine(own.steer->device, own.steer->axis);
    if (const auto& pedal = own.pedal(part); part != WheelPart::Steer && pedal)
        return mine(pedal->device, pedal->axis);
    const Known known = knownWheel(devices);
    if (!known.layout || part == WheelPart::Handbrake)
        return std::nullopt;
    const std::size_t axis = part == WheelPart::Steer      ? known.layout->steer
                             : part == WheelPart::Throttle ? known.layout->throttle
                             : part == WheelPart::Brake    ? known.layout->brake
                                                           : known.layout->clutch;
    if (!known.has(axis, own))
        return std::nullopt;
    return WheelPlace{.name = known.device->name, .axis = static_cast<int>(axis)};
}

double leverPulled(const std::vector<InputDevice>& devices, const std::optional<WheelAxis>& lever) {
    const InputDevice* device = lever ? plugged(devices, lever->device) : nullptr;
    if (device == nullptr)
        return 0.0;
    return pedalValue(heardValue(*device, static_cast<std::size_t>(lever->axis), lever->idle),
                      {lever->idle, lever->full});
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

bool isWheel(const InputDevice& device, const WheelAxes& own) {
    return layoutOf(device) != nullptr ||
           (own.steer && !isPad(device) && deviceKey(device) == own.steer->device);
}

bool wheelMayDrive(std::string_view choice) {
    return choice != "controller" && choice != "keyboard";
}

bool padMayDrive(std::string_view choice) {
    return choice != "keyboard";
}

std::optional<std::uint32_t> drivingDevice(const std::vector<InputDevice>& devices, const WheelAxes& own,
                                           std::string_view choice) {
    if (wheelMayDrive(choice))
        if (const auto wheel = readWheel(devices, own))
            return wheel->device;
    // The one that `readPad` takes
    const auto pad = std::ranges::find_if(devices, isPad);
    return padMayDrive(choice) && pad != devices.end() ? std::optional(pad->id) : std::nullopt;
}

std::string deviceKey(const InputDevice& device) {
    return std::format("{:04x}:{:04x}", device.vendor, device.product);
}

DeviceButtons readButtons(const std::vector<InputDevice>& devices, const WheelButtons& buttons,
                          const std::optional<WheelAxis>& lever) {
    DeviceButtons out;
    out.lever = leverPulled(devices, lever);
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
        if (const auto menu = menuButtonsOf(device))
            for (std::size_t i = 0; i < kMenuButtons; i++)
                out.menu[i] = out.menu[i] || (*menu)[i];
    }
    return out;
}

} // namespace lcd
