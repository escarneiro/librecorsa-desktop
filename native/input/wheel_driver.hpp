#pragma once

#include <optional>
#include <string>
#include <string_view>

/// What a wheel's own driver says about its settings, where the system lets us read it. On Linux, the Logitech
/// drivers (hid-logitech, new-lg4ff) keep the rotation in a `range` file beside the device in /sys.
namespace lcd {

/// The file that holds the rotation of the device at `devicePath` (as SDL gives it: /dev/input/eventN or
/// /dev/hidrawN), under `system` (/sys)
/// @returns nothing where there is none to read
std::optional<std::string> rotationFile(std::string_view devicePath, std::string_view system = "/sys");

/// The rotation lock to lock (degrees) in such a file
/// @returns nothing without the file, or with nonsense in it
std::optional<double> readRotation(const std::string& file);

} // namespace lcd
