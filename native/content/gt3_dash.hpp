#pragma once

#include "content/dash_page.hpp"

#include <array>
#include <optional>
#include <string>

namespace lcd {

/// The dashes of the GT3 cars that come with the game, whose models have only a photo of a page (the web's
/// `gt3-dash-display.ts`), and the page in the LC-LMDH's steering wheel.
enum class DashLayout {
    /// The Bosch DDU of the AMG GT3 and the LC-GT3
    Ddu,
    /// The M4 GT3's, with the lights in its frame
    Bmw,
    /// The LC-LMDH's, with the battery and the electric motor
    Lmdh
};

/// What matters most of what a dash has to warn of
struct DashBanner {
    enum class Tone { Critical, Warning, Yellow };
    std::string text;
    Tone tone = Tone::Critical;

    bool operator==(const DashBanner&) const = default;
};
std::optional<DashBanner> dashBanner(const DashReadings& now);

/// What a page remembers from one frame to the next
class DashMemory {
public:
    /// In each frame, so that no lap and no turned dial is missed
    void look(const DashReadings& now, double milliseconds);

    enum class Dial { Traction, Abs, Map, Bias };
    struct Turned {
        Dial dial = Dial::Traction;
        double value = 0.0;
    };
    /// The dial to show large for a moment after it was turned
    std::optional<Turned> turned(double milliseconds) const;
    bool showsLastLap(double milliseconds) const { return milliseconds < lastLapUntil_; }
    /// Litres
    std::optional<double> fuelPerLap() const { return fuelPerLap_; }

private:
    std::optional<int> lap_;
    double fuelAtStart_ = 0.0;
    std::optional<double> fuelPerLap_;
    double lastLapUntil_ = 0.0;
    std::optional<std::array<double, 4>> dials_;
    std::optional<Turned> turned_;
    double turnedUntil_ = 0.0;
};

/// The units that a page is laid out in, and the picture that it is painted on
struct DashSheet {
    std::array<int, 2> units;
    std::array<int, 2> pixels;
};
DashSheet sheetOf(DashLayout layout);

/// @param revLights where the shift lights begin, and all are lit
Page dashPage(DashLayout layout, const DashReadings& now, const std::array<double, 2>& revLights,
              double milliseconds, const DashMemory& memory);

/// What a row of shift lights shows, which light up in pairs from its ends
struct LightRow {
    /// The number of pairs
    int lit = 0;
    /// All of them flash, to shift
    bool shift = false;
};
/// @param flashes how long they stay lit, and dark, at the shift point (ms)
LightRow lightRow(double rpm, const std::array<double, 2>& revLights, int lights, double milliseconds,
                  double flashes);
/// Where one of them is: 0 at the ends of the row, 1 in its middle
double inRow(int light, int lights);

} // namespace lcd
