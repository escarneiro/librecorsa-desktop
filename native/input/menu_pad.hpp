#pragma once

// Menus on a gamepad or a wheel's buttons (the web's useFocusNav poller and input-mode.ts): which menu buttons a
// device holds, the presses and held directions' repeats they make, and which family of pad it is for the prompts.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "input/devices.hpp"

namespace lcd {

/// The menu's buttons, in the web's order
enum class MenuButton { Up, Down, Left, Right, Accept, Back, Start, PreviousTab, NextTab, Reset, Alt, PageBack, PageOn };
inline constexpr std::size_t kMenuButtons = 13;
using MenuButtons = std::array<bool, kMenuButtons>;

/// A way the menu cursor moves
enum class NavDir { Up, Down, Left, Right };

/// A part's box on the screen, y down
struct NavBox {
    double left = 0;
    double top = 0;
    double width = 0;
    double height = 0;
    double right() const { return left + width; }
    double bottom() const { return top + height; }
};

/// The nearest box from `from` that way: the gap along the way plus two and a half times the miss sideways
/// (useFocusNav's `nearest`). Boxes ahead by 2 px or less, and boxes the same as `from`, don't count.
/// @returns its index, or -1
int nearestBox(const NavBox& from, const std::vector<NavBox>& boxes, NavDir dir);

/// Whose names a pad's buttons go by in the prompts
enum class PadFamily { Xbox, PlayStation, Generic };

/// A stick pushed past this moves the cursor
inline constexpr double kMenuStickThreshold = 0.6;
/// A held direction repeats after this, then every kMenuRepeatRateMs
inline constexpr double kMenuRepeatDelayMs = 360;
inline constexpr double kMenuRepeatRateMs = 110;
/// An analog trigger counts as pressed past this, as Chromium's gamepad buttons do (30 of 255)
inline constexpr double kTriggerPressed = 30.0 / 255.0;

/// SDL's gamepad buttons, by their place (SDL_GamepadButton)
enum class PadButton {
    South,
    East,
    West,
    North,
    Back,
    Guide,
    Start,
    LeftStick,
    RightStick,
    LeftShoulder,
    RightShoulder,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
};

/// SDL's hat bits (SDL_HAT_UP and so on)
inline constexpr std::uint8_t kHatUp = 1;
inline constexpr std::uint8_t kHatRight = 2;
inline constexpr std::uint8_t kHatDown = 4;
inline constexpr std::uint8_t kHatLeft = 8;

/// Logitech's HID++ wheels (G920, G923 for Xbox), whose buttons are an Xbox pad's in their own order
bool isLogitechHidppWheel(const InputDevice& device);

/// The menu buttons a device holds: a gamepad's D-pad or left stick, face buttons, shoulders and triggers; a wheel
/// with a hat its hat and first two buttons (a HID++ wheel all of them, in its order). None for any other device,
/// whose resting axes (pedals) must not move the cursor.
std::optional<MenuButtons> menuButtonsOf(const InputDevice& device);

/// Whether a gamepad is being used: a button down, a stick past half way or a trigger pressed (input-mode.ts).
/// Never for other devices: a wheel's resting pedals would keep taking the prompts.
bool padActive(const InputDevice& device);

/// From the device's name and USB vendor, as the web tells them from the browser's id
PadFamily padFamilyOf(const InputDevice& device);

/// What the menu buttons did in one poll: each press, and each repeat of a direction held
struct MenuPress {
    MenuButton button;
    /// Steps a slider by a tenth of its range: a trigger held
    bool big = false;
    /// The device's id
    std::uint32_t device = 0;
};

/// Follows every device's menu buttons from poll to poll. A device seen for the first time, or polled while the
/// menus don't listen, only sets its baseline: a button held from before is no press.
class MenuPadReader {
public:
    /// The presses since the last poll. `listening` false while no menu takes the buttons (driving, a control being
    /// captured), which keeps the baselines current.
    std::vector<MenuPress> poll(const std::vector<InputDevice>& devices, double nowMs, bool listening = true);

    /// The gamepad that was taken up in the last poll (a button or stick that wasn't before), for the prompts
    std::optional<std::uint32_t> woke() const { return woke_; }

private:
    struct Held {
        MenuButtons buttons{};
        std::array<double, 4> repeatAt{};
    };
    std::map<std::uint32_t, Held> held_;
    std::map<std::uint32_t, bool> active_;
    std::optional<std::uint32_t> woke_;
};

} // namespace lcd
