#pragma once

#include "content/bindings.hpp"
#include "input/button_actions.hpp"
#include "input/devices.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

/// Waits for the button, stick or lever that the player gives to an action in the settings (the web's
/// `button-capture.ts`)
namespace lcd {

/// Of these two moments of a gamepad, the button that went down between them, the lowest number first
std::optional<int> newlyPressedButton(const PadReading& before, const PadReading& now);
/// A button that went down, else the half of a stick's axis that was pushed far since the capture began
/// @param rest the gamepad as the capture began: a stick held away from its middle then isn't meant
std::optional<PedalSource> newlyPressedPedal(const PadReading& rest, const PadReading& before,
                                             const PadReading& now);

class InputCapture {
public:
    enum class Wants {
        /// A key, which the window hands over by itself: here only the time runs out
        Key,
        PadButton,
        PadPedal,
        /// A button or hat of a wheel or of what is plugged in beside it
        DeviceButton,
        /// An axis pulled all the way and let go: a handbrake lever
        Lever,
    };
    struct Caught {
        std::optional<int> padButton;
        std::optional<PedalSource> pedal;
        std::optional<WheelButton> button;
        std::optional<WheelAxis> lever;
    };

    /// With nothing pressed for this long it gives up: every button of a gamepad can be bound, so none is
    /// left to cancel with
    static constexpr double kGivesUpMs = 6000.0;

    void start(Wants wants, const std::vector<InputDevice>& devices, double nowMs);
    void stop(double nowMs);
    bool running() const { return wants_.has_value(); }

    /// Once a frame. What was pressed may be refused: it goes on until stop(), or until the time is up.
    Caught update(const std::vector<InputDevice>& devices, double nowMs);

    /// The menus take no buttons: while it runs, and then until those pressed are let go (for 2 s at most: a
    /// button that is stuck would leave every menu dead)
    bool holdsMenus(const std::vector<InputDevice>& devices, double nowMs);

private:
    struct Device {
        std::vector<bool> buttons;
        std::vector<std::uint8_t> hats;
        /// Where each axis rested, once it has said so
        std::vector<std::optional<double>> rest;
        /// The furthest each went from there
        std::vector<double> furthest;
    };
    std::optional<WheelButton> deviceButton(const std::vector<InputDevice>& devices);
    std::optional<WheelAxis> lever(const std::vector<InputDevice>& devices, double nowMs);

    std::optional<Wants> wants_;
    double givesUpAt_ = 0.0;
    /// The menus' wait after it
    std::optional<double> waitsUntil_;
    std::optional<PadReading> padRest_;
    std::optional<PadReading> padBefore_;
    std::map<std::uint32_t, Device> before_;
};

} // namespace lcd
