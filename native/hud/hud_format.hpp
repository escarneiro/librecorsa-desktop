#pragma once

#include <array>
#include <optional>
#include <string>

/// The HUD's numbers as the web version writes them (`hud-format.ts`, `DeltaBadge.tsx`, `hud-style-parts.tsx`,
/// `third-party-data.ts`). UTF-8: the delta's minus is U+2212, its level sign U+00B1.
namespace lcd::hud {

/// A live delta's text with no time to show
inline constexpr const char* kNoTime = "--.---";

/// m:ss.mmm, h:mm:ss.mmm past an hour; "-:--.---" for none, a zero or less, or not a number (`formatLapTime`)
std::string formatLapTime(std::optional<double> ms);

/// The running lap's clock: it holds at 0 on the out-lap, where no lap is timed yet (`lapClockMs`)
inline double lapClockMs(double currentLapTimeMs, bool outLap) {
    return outLap ? 0.0 : currentLapTimeMs;
}

/// `lapClockMs` as m:ss.mmm, "0:00.000" while it holds (`formatLapClock`)
std::string formatLapClock(double currentLapTimeMs, bool outLap);

/// A signed time in seconds: "+0.214", "−0.087", "±0.000" (`DeltaBadge`'s `formatDelta`)
std::string formatDelta(double seconds, int digits = 3);

/// Decimals for a delta that keeps the width of an ordinary one (`deltaDigits`)
int deltaDigits(double seconds, int digits = 3);

/// A live delta as wide as "+0.000": "+41.84", "+123.4", held at ±999.9; `kNoTime` when not finite
/// (`formatDeltaFit`)
std::string formatDeltaFit(double seconds, int digits = 3);

enum class SpeedUnit { Kmh, Mph };
/// km/h in a mile an hour (`units.ts`)
inline constexpr double kKmhPerMph = 1.609344;

/// A speed in km/h as a whole number in the unit (`formatSpeed`)
std::string formatSpeed(double kmh, SpeedUnit unit = SpeedUnit::Kmh);

/// "km/h" or "mph"
const char* speedUnit(SpeedUnit unit);

/// "R", "N", or the gear's number (`gearLabel`)
std::string gearLabel(double gear);

/// The best sectors added up, once each has a best above 0 (`idealLapMs`)
std::optional<double> idealLapMs(const std::array<std::optional<double>, 3>& bestSectorTimesMs);

/// The lap the live delta foretells: the best plus the delta (`predictedLapMs`)
std::optional<double> predictedLapMs(std::optional<double> bestLapMs, std::optional<double> deltaS);

/// Laps that so much fuel lasts (kg), once a lap's use was measured (`fuelLapsLeft`)
std::optional<double> fuelLapsLeft(double fuel, std::optional<double> perLap);

} // namespace lcd::hud
