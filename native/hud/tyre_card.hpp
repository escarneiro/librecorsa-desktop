#pragma once

#include "sim/drive_state.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

/// What the web version's tyre and brake card (`TyreBrakeGrid` in `TyreBrakeWidget.tsx`, the Garage's "Tyres and
/// brakes now") shows of the four corners, worked out as it does: the text, the heat colours mixed as there, and the
/// bars' fills. Its tooltips are left out. Temperatures in °C and pressures in psi come in; the player's units go out.
namespace lcd::hud {

/// A colour as the web mixes it: each channel rounded, NaN where a reading wasn't a number
struct Rgb {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    bool operator==(const Rgb&) const = default;
};

/// "rgb(r, g, b)", as the web writes it in a style
std::string cssText(const Rgb& colour);

/// The semantic colours the heat is mixed from (`--lc-sem-*`): the standard palette unless given
struct HeatPalette {
    Rgb cold{0x00, 0xe5, 0xff};
    Rgb ideal{0x00, 0xe6, 0x76};
    Rgb caution{0xff, 0xb3, 0x00};
    Rgb hot{0xff, 0x2a, 0x3c};
};

/// The tread's colour against the tyre's working window (`tyreHeatColor`)
Rgb tyreHeatColour(double celsius, const std::array<double, 2>& window, const HeatPalette& palette = {});
/// The brake disc's glow (`brakeGlowColor`)
Rgb brakeGlowColour(double celsius, const HeatPalette& palette = {});

enum class TemperatureUnit { Celsius, Fahrenheit };
enum class PressureUnit { Bar, Psi };

/// Whole, with "°", or "°C" / "°F" when `withUnit` (`formatTemp`)
std::string formatTemperature(double celsius, TemperatureUnit unit, bool withUnit = false);
/// psi in the unit, without it: 2 places in bar, 1 in psi (`formatPressurePsi`)
std::string formatPressure(double psi, PressureUnit unit);
/// A difference, signed with U+2212 for less, unsigned when it shows as 0 (`formatPressureDeltaPsi`)
std::string formatPressureDelta(double psi, PressureUnit unit);

/// The palette's colours that the card writes its words in
enum class CardTone { Fog, Slate, Ideal, Caution, Loss };

/// Graining, blistering, a flat spot, dirt: in this order, once at `kConditionShown`
enum class TyreCondition { Grain, Blister, FlatSpot, Dirt };
inline constexpr double kConditionShown = 0.12;

struct TyreCornerReadings {
    /// The tyre's outline in its overall heat, and each tread strip's fill (left to right as seen from behind)
    Rgb edge;
    std::array<Rgb, 3> bands;
    /// How high the strips are filled: the tread left, at least 6 %
    double treadFill = 0.0;
    /// The strips' letters from the left: outer, middle, inner on the left tyres, the other way on the right
    bool innerLeft = false;
    /// A flat spot's mark, by its opacity
    std::optional<double> flatSpot;

    /// The disc's bar, 4 % to 100 % at 1100 °C, its colour, and the core's tick from 0 to 1
    double brakeFill = 0.0;
    Rgb brakeColour;
    std::optional<double> coreTick;

    /// The tread left, "87%"
    std::string life;
    CardTone lifeTone = CardTone::Fog;
    /// Overall, "94°", in the heat colour
    std::string temperature;
    Rgb temperatureColour;
    std::string pressure;
    /// To the best pressure, in brackets
    std::string pressureDelta;
    CardTone deltaTone = CardTone::Slate;
    /// The disc's, in its glow
    std::string brake;
    /// "μ88" when the pads have lost grip
    std::string padGrip;
    std::vector<TyreCondition> conditions;
};

struct TyreCardReadings {
    /// The working window, "85°–105°C"
    std::string window;
    std::array<TyreCornerReadings, kWheels> corners;
};

TyreCardReadings tyreCardReadings(const std::array<TyreReading, kWheels>& tyres, const std::array<double, 2>& window,
                                  TemperatureUnit temperature, PressureUnit pressure, const HeatPalette& palette = {});

} // namespace lcd::hud
