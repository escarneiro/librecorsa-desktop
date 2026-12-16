#pragma once

#include "input/devices.hpp"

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

/// Reads a wheel we know, or any gamepad: the left stick steers, the right trigger is the throttle and the
/// left one the brake. As the device gives them: no dead zone, no filter. Axes that haven't said anything yet
/// count as centred and released.
/// @returns nothing for other devices, whose axes could be anything
std::optional<DriverControls> readControls(const InputDevice& device);

} // namespace lcd
