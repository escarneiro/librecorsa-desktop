#pragma once

#include <optional>

/// The headlights' switch and the flash, frame by frame: the web's `headlight-button.ts` and what
/// `drive-session.ts` does with it. Times are in milliseconds, from any start.
namespace lcd {

/// A gamepad's button for both: a press flashes, until it has been held for half a second; then the lights
/// are switched instead
class HeadlightButton {
public:
    struct Step {
        bool flash = false;
        /// Once for each time it is held
        bool switches = false;
    };
    /// @param active whether the car is driven, not in a menu: else the button does nothing
    Step update(bool held, double nowMs, bool active);

private:
    bool before_ = false;
    std::optional<double> sinceMs_;
};

/// Whether the high beam shows: while it is wanted, and long enough to be seen after a tap
class FlashTimer {
public:
    bool update(bool wanted, double nowMs, bool active);

private:
    bool wanted_ = false;
    std::optional<double> sinceMs_;
};

/// On in the dark and in rain by themselves, until the player says otherwise
class HeadlightSwitch {
public:
    /// @param sunElevation in degrees
    /// @param rain 0 to 1
    bool on(double sunElevation, double rain) const;
    /// The other way than now
    void turn(double sunElevation, double rain) { chosen_ = !on(sunElevation, rain); }
    /// As when another time of day or weather is picked
    void leaveToGame() { chosen_.reset(); }

private:
    std::optional<bool> chosen_;
};

} // namespace lcd
