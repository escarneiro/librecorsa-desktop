#pragma once

#include "input/devices.hpp"
#include "input/driving.hpp"
#include "input/menu_pad.hpp"
#include "input/wheel.hpp"

#include <cstddef>
#include <optional>

namespace lcd {

/// What a driver does with steering and pedals
struct DriverControls {
    /// -1 full left to 1 full right, of the wheel's or the stick's own range
    double steer = 0.0;
    /// 0 released to 1 fully down
    double throttle = 0.0;
    double brake = 0.0;
    /// Nothing where the device has none
    std::optional<double> clutch;
};

/// Reads a wheel we know, or any gamepad: its left stick steers, and its right stick is the throttle when
/// pushed up and the brake when pulled down. As the device gives them: no dead zone, no filter. Axes that
/// haven't said anything yet count as centred and released.
/// @returns nothing for other devices, whose axes could be anything
std::optional<DriverControls> readControls(const InputDevice& device);

/// Whether the steering readControls() gives is real, rather than taken as centred for want of news
bool steeringHeard(const InputDevice& device);

/// The first wheel we know, for driving: its rim, its pedals (as raw axes, resting at 1 and fully down at
/// -1), and the rotation its driver is set to. Nothing without one.
std::optional<WheelReading> readWheel(const std::vector<InputDevice>& devices);

/// The first gamepad that isn't a wheel we know, for driving: its sticks, triggers and buttons. Nothing
/// without one.
std::optional<PadReading> readPad(const std::vector<InputDevice>& devices);

/// A gamepad to drive with, not a wheel that says it is one
bool isPad(const InputDevice& device);
/// The axis turns a wheel we know, or is one of its pedals
bool drivesWheel(const InputDevice& device, std::size_t axis);

/// What the settings call a device: its USB vendor and product, "046d:c24f"
std::string deviceKey(const InputDevice& device);

/// The buttons of wheels and of what else is plugged in: button boxes, shifters, handbrakes
struct DeviceButtons {
    /// The actions bound to those held
    ActionSet held;
    /// The handbrake lever, from 0 to 1
    double lever = 0.0;
    /// The menus' own buttons
    MenuButtons menu{};
};
DeviceButtons readButtons(const std::vector<InputDevice>& devices, const WheelButtons& buttons,
                          const std::optional<WheelAxis>& lever);

} // namespace lcd
