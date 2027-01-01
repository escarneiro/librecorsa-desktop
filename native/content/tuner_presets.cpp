#include "content/tuner_presets.hpp"

#include "core/jsmath.hpp"
#include "sim/car_data.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

struct Range {
    double least;
    double most;
    /// Kept to one decimal, not whole
    bool tenths = false;
};
/// By TunerDial
constexpr std::array<Range, kTunerDials> kRanges{{{0.0, 12.0},
                                                  {1.0, 12.0},
                                                  {0.0, 12.0},
                                                  {0.0, 12.0},
                                                  {45.0, 80.0, true},
                                                  {0.0, 6.0, true},
                                                  {1.0, 12.0},
                                                  {1.0, 12.0},
                                                  {1.0, 12.0},
                                                  {1.0, 5.0},
                                                  {0.0, 1000.0},
                                                  {0.0, 1000.0},
                                                  {0.0, 4.0}}};

GarageTuner dials(double map, double entry, double mid, double exit, EnergyMode mode,
                  std::optional<double> migration = {}) {
    GarageTuner out;
    const auto put = [&out](TunerDial dial, double value) { out[static_cast<std::size_t>(dial)] = value; };
    put(TunerDial::EngineMap, map);
    put(TunerDial::DiffEntry, entry);
    put(TunerDial::DiffMid, mid);
    put(TunerDial::DiffExit, exit);
    put(TunerDial::EnergyMode, energyOnDial(mode));
    if (migration)
        put(TunerDial::BrakeMigrationPct, *migration);
    return out;
}

} // namespace

const TunerPresets& usualTunerPresets() {
    static const TunerPresets presets{
        {{"quali", "Quali", "QUAL", dials(1.0, 3.0, 6.0, 7.0, EnergyMode::Push), std::nullopt},
         {"race", "Race", "RACE", dials(2.0, 4.0, 5.0, 5.0, EnergyMode::Race), std::nullopt},
         {"outlap", "Out Lap", "OUT", dials(3.0, 5.0, 5.0, 4.0, EnergyMode::Charge), std::nullopt},
         {"wet", "Wet / Save", "WET", dials(5.0, 6.0, 4.0, 3.0, EnergyMode::Balanced, 1.0), std::nullopt}}};
    return presets;
}

std::optional<double> keptDial(TunerDial dial, double value) {
    if (!std::isfinite(value))
        return std::nullopt;
    const Range& range = kRanges[static_cast<std::size_t>(dial)];
    const double held = clamp(value, range.least, range.most);
    return range.tenths ? js::round(held * 10.0) / 10.0 : js::round(held);
}

GarageTuner presetFor(const TunerPreset& preset, const GarageTuner& car) {
    GarageTuner out;
    for (std::size_t i = 0; i < kTunerDials; i++)
        if (preset.dials[i] && car[i])
            out[i] = preset.dials[i];
    return out;
}

std::optional<std::size_t> matchingPreset(const TunerPresets& presets, const GarageTuner& car) {
    constexpr double kSame = 0.05;
    for (std::size_t p = 0; p < presets.size(); p++) {
        const GarageTuner wanted = presetFor(presets[p], car);
        bool any = false;
        bool all = true;
        for (std::size_t i = 0; i < kTunerDials; i++) {
            if (!wanted[i])
                continue;
            any = true;
            all = all && !(std::abs(*wanted[i] - *car[i]) > kSame);
        }
        if (any && all)
            return p;
    }
    return std::nullopt;
}

TunerPreset capturedPreset(const TunerPreset& preset, const GarageTuner& car) {
    TunerPreset out = preset;
    out.dials = {};
    out.driveMode.reset();
    for (std::size_t i = 0; i < kTunerDials; i++) {
        const auto dial = static_cast<TunerDial>(i);
        // The motor's are left out there too
        if (!car[i] || dial == TunerDial::MotorDeployKw || dial == TunerDial::RegenKw)
            continue;
        const bool tenths = kRanges[i].tenths;
        out.dials[i] = tenths ? js::round(*car[i] * 10.0) / 10.0 : *car[i];
    }
    return out;
}

} // namespace lcd
