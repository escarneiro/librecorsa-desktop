#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct SDL_Gamepad;
struct SDL_Joystick;

namespace lcd {

struct InputAxis {
    /// -1 to 1
    double value = 0.0;
    /// Whether the device has really said so. Until a wheel or pedal first moves, Linux gives a made-up 0,
    /// which for some axes means the far end: steering hard left, the pedals floored.
    bool heard = false;
};

/// The axes of every gamepad, in this order. Sticks: -1 left or up; triggers: 0 to 1.
enum class GamepadAxis { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger };

struct InputDevice {
    /// Not used again when a device is unplugged and comes back
    std::uint32_t id = 0;
    std::string name;
    std::uint16_t vendor = 0;
    std::uint16_t product = 0;
    /// A DualShock, an Xbox controller or the like: its axes are those of GamepadAxis, whatever the make. The
    /// axes and buttons of other devices are numbered as their driver does.
    bool gamepad = false;
    std::vector<InputAxis> axes;
    std::vector<bool> buttons;
    /// What each button is called: as printed on a gamepad's where that is known, else a number
    std::vector<std::string> buttonNames;
    /// A raw device's hats (a wheel's D-pad), each SDL's bits: 1 up, 2 right, 4 down, 8 left. None on a gamepad,
    /// whose D-pad is buttons.
    std::vector<std::uint8_t> hats;
    /// A wheel's rotation lock to lock (degrees), where its driver says it
    std::optional<double> rotation;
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
    /// One of the two
    struct Handle {
        SDL_Gamepad* gamepad = nullptr;
        SDL_Joystick* joystick = nullptr;
    };
    static Handle open(std::uint32_t id);
    static void close(const Handle& handle);
    static InputDevice describe(std::uint32_t id, const Handle& handle);
    static void read(const Handle& handle, InputDevice& device);

    std::map<std::uint32_t, Handle> open_;
    std::vector<InputDevice> devices_;
    /// Where a wheel's driver keeps its rotation, by device
    std::map<std::uint32_t, std::string> rotationFiles_;
    /// Polls since the rotations were read
    unsigned sinceRotations_ = 0;
};

} // namespace lcd
