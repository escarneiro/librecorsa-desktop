#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct SDL_Joystick;

namespace lcd {

struct InputAxis {
    /// -1 to 1
    double value = 0.0;
    /// Whether the device has really said so. Until a wheel or pedal first moves, Linux gives a made-up 0,
    /// which for some axes means the far end: steering hard left, the pedals floored.
    bool heard = false;
};

struct InputDevice {
    /// Not used again when a device is unplugged and comes back
    std::uint32_t id = 0;
    std::string name;
    std::uint16_t vendor = 0;
    std::uint16_t product = 0;
    std::vector<InputAxis> axes;
    std::vector<bool> buttons;
};

/// The wheels, pedals and gamepads plugged in. Only one may exist at a time, and one thread has to do all
/// with it.
class InputDevices {
public:
    /// @throws std::runtime_error when SDL can't look for devices
    InputDevices();
    ~InputDevices();
    InputDevices(const InputDevices&) = delete;
    InputDevices& operator=(const InputDevices&) = delete;

    /// Reads them all, and takes note of those that came or went.
    /// @returns whether any did
    bool poll();

    /// As of the last poll(), in the order they were found
    const std::vector<InputDevice>& all() const { return devices_; }

private:
    std::map<std::uint32_t, SDL_Joystick*> open_;
    std::vector<InputDevice> devices_;
};

} // namespace lcd
