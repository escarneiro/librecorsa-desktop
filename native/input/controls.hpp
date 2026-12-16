#pragma once

#include "input/devices.hpp"

#include <span>

namespace lcd {

/// What a driver does with a wheel and pedals
struct DriverControls {
    /// -1 full left to 1 full right, of the wheel's own range
    double steer = 0.0;
    /// 0 released to 1 fully down
    double throttle = 0.0;
    double brake = 0.0;
    double clutch = 0.0;
};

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

/// The layout of a wheel we know, or nullptr
const WheelLayout* layoutOf(const InputDevice& device);

/// Reads a wheel. Axes that haven't said anything yet count as centred and released.
DriverControls readControls(const InputDevice& device, const WheelLayout& layout);

/// The device to drive with: the first wheel we know, else the first of any kind, else nullptr
const InputDevice* chooseDevice(std::span<const InputDevice> devices);

} // namespace lcd
