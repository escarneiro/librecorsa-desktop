#pragma once

#include "input/devices.hpp"
#include "input/driving.hpp"
#include "input/menu_pad.hpp"
#include "input/wheel.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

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

/// The wheel to drive with: the rim and pedals that the player calibrated, on whichever devices they are, and
/// for what they didn't the axes of the first wheel we know. An axis that hasn't said anything is at its
/// rest, and a pedal that isn't there is up. Nothing without a rim.
std::optional<WheelReading> readWheel(const std::vector<InputDevice>& devices, const WheelAxes& own = {});

/// The axis that a part of the wheel is read from
struct WheelPlace {
    /// Of the device: empty while it isn't plugged in
    std::string name;
    int axis = 0;
    /// The player calibrated it
    bool own = false;
};
std::optional<WheelPlace> placeOf(WheelPart part, const std::vector<InputDevice>& devices,
                                  const WheelAxes& own);
/// How far the handbrake's lever is pulled, 0 to 1
double leverPulled(const std::vector<InputDevice>& devices, const std::optional<WheelAxis>& lever);

/// The first gamepad that isn't a wheel we know, for driving: its sticks, triggers and buttons. Nothing
/// without one.
std::optional<PadReading> readPad(const std::vector<InputDevice>& devices);

/// A gamepad to drive with, not a wheel that says it is one
bool isPad(const InputDevice& device);
/// The wheel to drive with: one we know, or the one whose rim the player calibrated
bool isWheel(const InputDevice& device, const WheelAxes& own);

/// What the player chose to drive with (`desktop.activeDevice`): "auto" is the wheel where there is one, else
/// the gamepad. A device that isn't chosen neither steers nor feels a force. The keys always drive.
bool wheelMayDrive(std::string_view choice);
/// @param choice with "wheel" it still does while no wheel is plugged in
bool padMayDrive(std::string_view choice);
/// The device that drives with that choice, by its id; nothing where only the keys do
std::optional<std::uint32_t> drivingDevice(const std::vector<InputDevice>& devices, const WheelAxes& own,
                                           std::string_view choice);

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
