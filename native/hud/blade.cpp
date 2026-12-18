#include "hud/blade.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/rev_range.hpp"

#include <cmath>

namespace lcd::hud {

namespace {

Tone bandTone(RevLedBand band) {
    switch (band) {
    case RevLedBand::Green:
        return Tone::Green;
    case RevLedBand::Yellow:
        return Tone::Yellow;
    case RevLedBand::Red:
        return Tone::Red;
    case RevLedBand::Shift:
        break;
    }
    return Tone::Shift;
}

} // namespace

BladeReadings bladeReadings(const BladeInputs& t) {
    BladeReadings r;
    r.speed = formatSpeed(t.speedKmh, t.unit);
    r.speedUnit = speedUnit(t.unit);
    r.gear = gearLabel(t.gear);

    // The rev lights (`revLights`) and the gear's tile
    const double revFull = t.revRange[1];
    r.shift = atShiftPoint(t.rpm, revFull);
    const RevLeds leds = revLeds(t.rpm, t.revRange, kRevLeds);
    for (int i = 0; i < kRevLeds; i++) {
        const auto k = static_cast<std::size_t>(i);
        r.ledOn[k] = leds.atShift || i < leds.lit;
        r.ledTone[k] = leds.atShift ? Tone::Shift : bandTone(revLedBand(i, kRevLeds));
    }

    // DeltaCell
    const bool known = t.deltaS && std::isfinite(*t.deltaS);
    r.delta = known ? formatDeltaFit(*t.deltaS) : kNoTime;
    r.deltaTone = !known ? Tone::Slate : *t.deltaS <= 0.0 ? Tone::Gain : Tone::Loss;
    const double side = known ? js::min(1.0, std::abs(*t.deltaS)) : 0.0;
    r.deltaBar = known && side > 0.004 ? side : 0.0;
    r.deltaGaining = known && *t.deltaS <= 0.0;

    // RpmCell
    const double frac = js::min(1.0, js::max(0.0, t.rpm / js::max(1.0, revFull)));
    r.rpm = js::text(js::round(t.rpm));
    r.rpmBar = frac;
    r.rpmTone = r.shift ? Tone::Shift : frac >= 0.94 ? Tone::Red : frac >= 0.86 ? Tone::Caution : Tone::Chalk;

    // LapTiming, alone on the circuit: the session's best is the player's own
    const std::optional<double> sessionBest =
        t.bestLapTimeMs && *t.bestLapTimeMs > 0.0 ? t.bestLapTimeMs : std::optional<double>();
    const bool bestIsSession = t.bestLapTimeMs && sessionBest && *t.bestLapTimeMs <= *sessionBest + 0.5;
    const std::optional<double> optimal = idealLapMs(t.bestSectorTimesMs);
    const std::optional<double> predicted = t.outLap ? std::nullopt : predictedLapMs(t.bestLapTimeMs, t.deltaS);
    r.lapClock = formatLapClock(t.currentLapTimeMs, t.outLap);
    r.lapInvalid = t.lapInvalid;
    r.tag = t.lapInvalid                                  ? BladeReadings::Tag::Invalid
            : t.outLap                                    ? BladeReadings::Tag::OutLap
            : t.deltaS && *t.deltaS < 0.0 && !t.outLap ? BladeReadings::Tag::OnPb
                                                          : BladeReadings::Tag::None;
    r.last = formatLapTime(t.lastLapTimeMs);
    r.lastInvalid = !t.lastLapValid;
    r.lastMark = !t.lastLapValid && t.lastLapTimeMs && *t.lastLapTimeMs != 0.0 && !std::isnan(*t.lastLapTimeMs);
    r.best = formatLapTime(t.bestLapTimeMs);
    // (`t.bestLapTimeMs ?`: a best of 0 is none)
    r.bestTone = t.bestLapTimeMs && *t.bestLapTimeMs != 0.0 && !std::isnan(*t.bestLapTimeMs)
                     ? (bestIsSession ? Tone::Best : Tone::Gain)
                     : Tone::Slate;
    r.optimal = formatLapTime(optimal);
    r.optimalKnown = optimal && *optimal != 0.0;
    r.predicted = formatLapTime(predicted);
    const bool foretold = predicted && t.deltaS;
    r.predictedTone = !foretold ? Tone::Slate : *t.deltaS <= 0.0 ? Tone::Gain : Tone::Loss;
    r.predictedTrend = !foretold ? 0 : *t.deltaS <= 0.0 ? 1 : -1;
    return r;
}

} // namespace lcd::hud
