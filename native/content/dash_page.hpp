#pragma once

#include "content/car_signals.hpp"
#include "sim/car_damage.hpp"
#include "sim/setup_data.hpp"
#include "sim/track_limits.hpp"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lcd {

// What the screens in a car's cockpit show, as rectangles and words for app/screen_painter to paint: the texts of its
// mod's digital_instruments.ini (the web's `ac-digital-items.ts`), the steering wheel's screen (`steering-display.ts`),
// and an odometer's figures

using ScreenColour = std::array<std::uint8_t, 3>;

/// Something painted on a screen, in its pixels from the top left; what comes later covers what came before
struct Stroke {
    enum class Align { Left, Centre, Right };
    /// Left, top, width and height; of words, where they are put, and nothing
    std::array<double, 4> box{};
    ScreenColour colour{};
    /// UTF-8; empty for a rectangle
    std::string words;
    /// The bold letters' size in pixels, as CSS has it
    int size = 0;
    Align align = Align::Left;
    /// Put by the letters' middle, rather than by the line they stand on
    bool byMiddle = false;
    /// Of the letters' own width
    double narrow = 1.0;
    /// Words that would be wider are pressed into this many pixels; 0 lets them run
    double widest = 0.0;
    /// Light letters, not bold
    bool light = false;
    /// On a black plate as high as the letters, and this much wider than the words, up to `widest`; 0 for
    /// none
    double plate = 0.0;

    bool operator==(const Stroke&) const = default;
};
using Page = std::vector<Stroke>;

/// A single-seater's flaps, as its wheel shows them
struct FlapSign {
    enum class State { Idle, Queued, Armed, Open };
    State state = State::Idle;
    /// Those of 2026, which open on every straight
    bool onStraights = false;

    bool operator==(const FlapSign&) const = default;
};

/// What the screens show of the drive
struct DashReadings {
    CarReadings car;
    /// From 1
    int lap = 1;
    // Milliseconds; none for a lap not driven yet
    double lapMs = 0.0;
    std::optional<double> bestMs;
    std::optional<double> lastMs;
    /// To the best lap, + slower
    std::optional<double> deltaMs;
    std::optional<int> tractionControl;
    /// °C: front left, front right, rear left, rear right
    std::array<double, 4> tyres{};
    /// The tyres' best temperatures, low and high
    std::optional<std::array<double, 2>> tyreWindow;
    std::optional<int> abs;
    std::optional<double> engineMap;
    /// The front's share (percent)
    std::optional<double> brakeBias;
    // They are cutting in
    bool tractionWorks = false;
    bool absWorks = false;
    std::optional<FlapSign> flaps;
    /// What the player has set of the car
    GarageTuner dials{};
    /// "PSH" and so on, of a single-seater's battery
    std::optional<std::string> energyMode;
    /// How much is gone (percent), as the temperatures
    std::array<double, 4> tyreWear{};
    /// A hybrid's: the battery's charge (percent) and the electric motor's power (kW, below 0 when it
    /// charges)
    double charge = 0.0;
    double motorPower = 0.0;
    // In a race
    std::optional<int> raceLap;
    std::optional<std::size_t> position;
    bool yellow = false;
    std::optional<DamageReading> damage;
    /// What race control says of the track's limits
    std::shared_ptr<const LimitsCall> call;
};

/// @param deltaS to the best lap, + slower
DashReadings dashReadingsOf(const DriveState& car, std::optional<double> deltaS);

/// One of the texts of digital_instruments.ini, as the converter hands it over (`digitalItems`)
struct DashText {
    /// On the steering wheel, or on the body
    bool onWheel = false;
    /// The node it is written on, in that of the wheel or body
    std::array<double, 16> frame{};
    std::string type;
    std::array<double, 3> position{};
    /// The text's height (m)
    double size = 0.0;
    /// sRGB and opacity, 0 to 1
    std::array<double, 4> colour{};
    double intensity = 1.0;
    std::string font;
    Stroke::Align align = Stroke::Align::Left;
    /// What a PLACE_HOLDER says
    std::optional<std::string> text;
    std::string prefix;
    std::string postfix;
    int decimals = 0;
    /// PERF has 2 decimals unless the mod says how many
    bool decimalsSaid = false;
    /// How far behind `position` its screen lies (m)
    double depth = 0.0;

    /// Nothing for an entry that isn't one
    static std::optional<DashText> in(const nlohmann::json& entry);

    /// How its font sets it, in heights of the text
    struct Font {
        /// Seven segments, rather than letters
        bool segments;
        double digitHeight;
        /// Under the digits
        double lift;
        double advance;
        /// The letters' width as a share of a plain font's
        double narrow;
        /// How far inside its position a text on the right ends
        double inset;
    };
    Font metrics() const;
    /// Its picture's size in pixels, and in metres
    std::array<int, 2> pixels() const;
    std::array<double, 2> metres() const;
    /// Where the picture's middle lies across the node
    double middle() const;

    /// What it says now; "" for a reading that the car doesn't have
    std::string saying(const DashReadings& now) const;
    /// White on nothing: the colour is the light's
    Page page(const std::string& saying) const;
};

/// A width-to-height ratio of 2, with the page itself in its middle
constexpr std::array<int, 2> kWheelScreen{512, 256};
/// The page: from its left edge, its width
constexpr double kWheelPageLeft = 36.0;
constexpr double kWheelPageWidth = 440.0;

struct WheelNotice;
/// The steering wheel's screen: rev lights, tyres, gear, speed and lap
/// @param revLights the first light and all lit
/// @param milliseconds for the lights' flashing at the shift point
/// @param notice a setting just changed, shown in the page's place
Page wheelPage(const DashReadings& now, const std::array<double, 2>& revLights, double milliseconds,
               const WheelNotice* notice = nullptr);

/// A change of the car's settings, which the wheel shows for a moment (the web's `WheelPopupTracker`)
struct WheelNotice {
    std::string title;
    std::string value;
    std::string detail;
    ScreenColour accent{};
    double until = 0.0;
};
class WheelNotices {
public:
    /// @param milliseconds rising from call to call
    /// @returns what to show now, or null
    const WheelNotice* look(const DashReadings& now, double milliseconds);

private:
    std::optional<GarageTuner> dials_;
    std::optional<std::string> mode_;
    /// Of the lap, by which a drive begun anew is known
    double lapMs_ = 0.0;
    int lap_ = 0;
    std::optional<WheelNotice> shown_;
};

/// The figures in an odometer's window on a dial (`extFx.odometers`)
struct Odometer {
    /// Since the last reset, with a last figure of tenths; or in all
    bool trip = false;
    bool miles = false;
    int digits = 6;
    /// Shares of the dial's picture: left, top, width, height
    std::array<double, 4> window{};
    ScreenColour colour{255, 255, 255};
    ScreenColour background{};
    std::optional<ScreenColour> lastColour;
    std::optional<ScreenColour> lastBackground;

    /// Nothing for one without a window
    static std::optional<Odometer> in(const nlohmann::json& entry);
    std::string saying(double kilometres) const;
    /// Over the dial's own picture
    /// @param width, height the picture's
    Page page(const std::string& saying, int width, int height) const;
};

} // namespace lcd
