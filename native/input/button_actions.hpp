#pragma once

#include "content/bindings.hpp"

#include <array>
#include <bitset>
#include <optional>

/// What the player's bindings make of a gamepad's and a wheel's buttons, frame by frame (the web's
/// `device-input.ts`)
namespace lcd {

using ActionSet = std::bitset<kPadActions>;
inline bool has(const ActionSet& set, PadAction action) {
    return set[static_cast<std::size_t>(action)];
}
inline void add(ActionSet& set, PadAction action) {
    set.set(static_cast<std::size_t>(action));
}

/// A gamepad as it is now
struct PadReading {
    // The sticks: -1 left to 1 right, -1 up to 1 down
    double leftX = 0.0;
    double leftY = 0.0;
    double rightX = 0.0;
    double rightY = 0.0;
    // 0 to 1
    double leftTrigger = 0.0;
    double rightTrigger = 0.0;
    /// Held, in the browser's numbers (kPadButtons)
    std::bitset<kPadButtons> buttons;

    bool held(int button) const {
        return button >= 0 && button < static_cast<int>(kPadButtons) &&
               buttons[static_cast<std::size_t>(button)];
    }
    /// 0 to 1: the triggers go all the way between
    double travel(int button) const {
        return button == kLeftTriggerButton    ? leftTrigger
               : button == kRightTriggerButton ? rightTrigger
               : held(button)                  ? 1.0
                                               : 0.0;
    }
    double axis(int number) const {
        return std::array{leftX, leftY, rightX, rightY,
                          0.0}[static_cast<std::size_t>(number >= 0 && number < 4 ? number : 4)];
    }
};

// A trigger that works as a button goes down here, and up again only here: a finger resting on it presses it
// once
inline constexpr double kTriggerDown = 0.22;
inline constexpr double kTriggerUp = 0.12;
bool triggerDown(double travel, bool wasDown);

/// The actions held now, and those pressed since the last frame. Asked for each frame, in the menus too, so
/// what is already held as they close is no press.
class ButtonActions {
public:
    struct Frame {
        ActionSet held;
        ActionSet pressed;
    };
    /// @param pad nothing without one
    /// @param wheel a wheel drives, or the keys alone: of the gamepad beside them only the buttons that don't
    /// drive the car count
    /// @param bound held on the wheel and on other devices
    Frame update(const PadButtons& buttons, const std::optional<PadReading>& pad, bool wheel,
                 const ActionSet& bound);

private:
    enum class Source { None, Pad, Wheel };
    Source source_ = Source::None;
    ActionSet before_;
    // The triggers were down
    bool left_ = false;
    bool right_ = false;
};

} // namespace lcd
