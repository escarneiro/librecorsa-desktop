#include "hud/tyre_card.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"

#include <charconv>
#include <cmath>
#include <limits>

namespace lcd::hud {

namespace {

constexpr double kPsiPerBar = 14.5037738;
/// U+2212
constexpr const char* kMinus = "\u2212";

Rgb scaled(const Rgb& a, double k) {
    return {a.r * k, a.g * k, a.b * k};
}

/// `mixRgb`: from a to b by u, held to 0..1 (NaN stays NaN), each channel rounded
Rgb mixed(const Rgb& a, const Rgb& b, double u) {
    const double k = js::max(0.0, js::min(1.0, u));
    return {js::round(a.r + (b.r - a.r) * k), js::round(a.g + (b.g - a.g) * k), js::round(a.b + (b.b - a.b) * k)};
}

double pressureIn(double psi, PressureUnit unit) {
    const double bar = psi / kPsiPerBar;
    return unit == PressureUnit::Psi ? bar * kPsiPerBar : bar;
}

int decimals(PressureUnit unit) {
    return unit == PressureUnit::Psi ? 1 : 2;
}

/// Number(text) for what toFixed writes: digits with one point, or NaN, Infinity
double numberOf(const std::string& text) {
    double out = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc() && end == text.data() + text.size() ? out : std::numeric_limits<double>::quiet_NaN();
}

CardTone deltaTone(double d) {
    const double size = std::fabs(d);
    return size <= 0.5 ? CardTone::Ideal : size <= 1.5 ? CardTone::Caution : CardTone::Loss;
}

} // namespace

std::string cssText(const Rgb& colour) {
    return "rgb(" + js::text(colour.r) + ", " + js::text(colour.g) + ", " + js::text(colour.b) + ")";
}

Rgb tyreHeatColour(double celsius, const std::array<double, 2>& window, const HeatPalette& palette) {
    const auto [lo, hi] = window;
    if (celsius < lo - 25.0)
        return mixed(scaled(palette.cold, 0.55), palette.cold, (celsius - (lo - 45.0)) / 20.0);
    if (celsius < lo)
        return mixed(palette.cold, palette.ideal, (celsius - (lo - 25.0)) / 25.0);
    if (celsius <= hi)
        return mixed(palette.ideal, palette.ideal, 0.0);
    if (celsius <= hi + 10.0)
        return mixed(palette.ideal, palette.caution, (celsius - hi) / 10.0);
    return mixed(palette.caution, palette.hot, (celsius - hi - 10.0) / 10.0);
}

Rgb brakeGlowColour(double celsius, const HeatPalette& palette) {
    if (celsius < 200.0)
        return mixed(scaled(palette.cold, 0.3), scaled(palette.cold, 0.6), celsius / 200.0);
    if (celsius < 450.0)
        return mixed(scaled(palette.cold, 0.6), palette.ideal, (celsius - 200.0) / 250.0);
    if (celsius < 850.0)
        return mixed(palette.ideal, palette.ideal, 0.0);
    return mixed(palette.ideal, palette.hot, (celsius - 850.0) / 150.0);
}

std::string formatTemperature(double celsius, TemperatureUnit unit, bool withUnit) {
    const double shown = unit == TemperatureUnit::Fahrenheit ? (celsius * 9.0) / 5.0 + 32.0 : celsius;
    const char* mark = !withUnit ? "\u00b0" : unit == TemperatureUnit::Fahrenheit ? "\u00b0F" : "\u00b0C";
    return js::text(js::round(shown)) + mark;
}

std::string formatPressure(double psi, PressureUnit unit) {
    return js::toFixed(pressureIn(psi, unit), decimals(unit));
}

std::string formatPressureDelta(double psi, PressureUnit unit) {
    std::string text = js::toFixed(std::fabs(pressureIn(psi, unit)), decimals(unit));
    if (numberOf(text) == 0.0)
        return text;
    return (psi > 0.0 ? "+" : kMinus) + text;
}

TyreCardReadings tyreCardReadings(const std::array<TyreReading, kWheels>& tyres, const std::array<double, 2>& window,
                                  TemperatureUnit temperature, PressureUnit pressure, const HeatPalette& palette) {
    TyreCardReadings out;
    out.window = formatTemperature(window[0], temperature) + "\u2013" + formatTemperature(window[1], temperature, true);
    for (std::size_t i = 0; i < kWheels; i++) {
        const TyreReading& t = tyres[i];
        TyreCornerReadings& c = out.corners[i];
        // `tireTempsC[i] || 0`
        const double temp = std::isnan(t.temp) ? 0.0 : t.temp;
        const double life = js::max(0.0, 100.0 - t.wearPct);
        c.edge = tyreHeatColour(temp, window, palette);
        for (std::size_t k = 0; k < 3; k++)
            c.bands[k] = tyreHeatColour(t.bands[k], window, palette);
        c.treadFill = js::max(6.0, life) / 100.0;
        // `innerIdx`: 2 on the left tyres
        c.innerLeft = i % 2 == 1;
        const std::array<std::pair<TyreCondition, double>, 4> levels{{{TyreCondition::Grain, t.graining},
                                                                      {TyreCondition::Blister, t.blistering},
                                                                      {TyreCondition::FlatSpot, t.flatSpot},
                                                                      {TyreCondition::Dirt, t.dirt}}};
        for (const auto& [condition, level] : levels) {
            if (!(level < kConditionShown)) {
                c.conditions.push_back(condition);
                if (condition == TyreCondition::FlatSpot)
                    c.flatSpot = 0.4 + 0.6 * js::min(1.0, level);
            }
        }

        c.brakeFill = js::max(0.04, js::min(1.0, t.brake / 1100.0));
        c.brakeColour = brakeGlowColour(t.brake, palette);
        c.coreTick = js::max(0.0, js::min(1.0, t.brakeCore / 1100.0));

        c.life = js::text(js::round(life)) + "%";
        c.lifeTone = life > 65.0 ? CardTone::Fog : life > 35.0 ? CardTone::Caution : CardTone::Loss;
        c.temperature = formatTemperature(temp, temperature);
        c.temperatureColour = c.edge;
        c.pressure = formatPressure(t.psi, pressure);
        const double delta = t.psi - t.bestPsi;
        c.pressureDelta = formatPressureDelta(delta, pressure);
        c.deltaTone = deltaTone(delta);
        c.brake = formatTemperature(t.brake, temperature);
        if (t.padGrip < 0.97)
            c.padGrip = "\u03bc" + js::text(js::round(t.padGrip * 100.0));
    }
    return out;
}

} // namespace lcd::hud
