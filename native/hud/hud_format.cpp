#include "hud/hud_format.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::hud {

namespace {

/// The largest live delta a readout spells out (s); beyond it the readout holds
constexpr double kDeltaFitMaxS = 999.9;

/// JavaScript's % on two numbers: the remainder keeps the dividend's sign
double remainder(double a, double b) {
    return std::fmod(a, b);
}

} // namespace

std::string formatLapTime(std::optional<double> ms) {
    if (!ms || !std::isfinite(*ms) || *ms <= 0.0)
        return "-:--.---";
    const double whole = std::floor(*ms);
    const double totalSec = std::floor(whole / 1000.0);
    const double totalMin = std::floor(totalSec / 60.0);
    const double hours = std::floor(totalMin / 60.0);
    const double secs = remainder(totalSec, 60.0);
    const double millis = remainder(whole, 1000.0);
    const std::string rest = js::padStart(js::text(secs), 2, '0') + "." + js::padStart(js::text(millis), 3, '0');
    return hours > 0.0 ? js::text(hours) + ":" + js::padStart(js::text(remainder(totalMin, 60.0)), 2, '0') + ":" + rest
                       : js::text(totalMin) + ":" + rest;
}

std::string formatLapClock(double currentLapTimeMs, bool outLap) {
    const double ms = lapClockMs(currentLapTimeMs, outLap);
    return ms > 0.0 ? formatLapTime(ms) : "0:00.000";
}

std::string formatDelta(double seconds, int digits) {
    const std::string v = js::toFixed(std::abs(seconds), digits);
    // Number(v) === 0: the digits are all noughts
    if (std::all_of(v.begin(), v.end(), [](char c) { return c == '0' || c == '.'; }))
        return "\u00b1" + v;
    return (seconds < 0.0 ? "\u2212" : "+") + v;
}

int deltaDigits(double seconds, int digits) {
    const double a = js::min(kDeltaFitMaxS, std::abs(seconds));
    int d = digits;
    for (double limit = 10.0; d > 1 && a >= limit - 0.5 * js::pow(10.0, -d); limit *= 10.0)
        d--;
    return d;
}

std::string formatDeltaFit(double seconds, int digits) {
    if (!std::isfinite(seconds))
        return kNoTime;
    const double s = js::max(-kDeltaFitMaxS, js::min(kDeltaFitMaxS, seconds));
    return formatDelta(s, deltaDigits(s, digits));
}

std::string formatSpeed(double kmh, SpeedUnit unit) {
    return js::text(js::round(unit == SpeedUnit::Mph ? kmh / kKmhPerMph : kmh));
}

const char* speedUnit(SpeedUnit unit) {
    return unit == SpeedUnit::Mph ? "mph" : "km/h";
}

std::string gearLabel(double gear) {
    return gear < 0.0 ? "R" : gear == 0.0 ? "N" : js::text(gear);
}

std::optional<double> idealLapMs(const std::array<std::optional<double>, 3>& bestSectorTimesMs) {
    double sum = 0.0;
    for (const std::optional<double>& s : bestSectorTimesMs) {
        if (!s || !(*s > 0.0))
            return std::nullopt;
        sum += *s;
    }
    return sum;
}

std::optional<double> predictedLapMs(std::optional<double> bestLapMs, std::optional<double> deltaS) {
    // `bestLapMs &&`: a best of 0 or NaN is none
    if (!bestLapMs || *bestLapMs == 0.0 || std::isnan(*bestLapMs) || !deltaS || !std::isfinite(*deltaS))
        return std::nullopt;
    return js::max(0.0, *bestLapMs + *deltaS * 1000.0);
}

std::optional<double> fuelLapsLeft(double fuel, std::optional<double> perLap) {
    if (!perLap || !(*perLap > 0.01) || !(fuel >= 0.0))
        return std::nullopt;
    return fuel / *perLap;
}

} // namespace lcd::hud
