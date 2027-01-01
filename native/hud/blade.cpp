#include "hud/blade.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/flap_words.hpp"
#include "hud/mfd_sheets.hpp"
#include "sim/rev_range.hpp"

#include <cmath>
#include <utility>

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

bool some(const std::optional<double>& ms) {
    return ms && *ms != 0.0 && !std::isnan(*ms);
}

BladeReadings::Dial dial(std::string value, bool working = false) {
    return {.value = std::move(value), .off = false, .working = working};
}

BladeReadings::Dial aid(double level, bool working) {
    if (level > 0.0)
        return dial(js::text(level), working);
    return {.value = "Off", .off = true, .working = working};
}

// LapTiming's row of three
void readSectors(const BladeInputs& t, BladeReadings& r) {
    const auto done = [&](std::size_t i) {
        return !t.outLap && static_cast<int>(i) + 1 < t.currentSector && t.sectorTimesMs[i] > 0.0;
    };
    const double clock = lapClockMs(t.currentLapTimeMs, t.outLap);
    double before = 0.0;
    for (std::size_t i = 0; i < 3; i++)
        if (done(i))
            before += t.sectorTimesMs[i];
    const double running = js::max(0.0, clock - before);
    for (std::size_t i = 0; i < 3; i++) {
        BladeReadings::Sector& out = r.sectors[i];
        const double ms = t.sectorTimesMs[i];
        const std::optional<double> best = t.bestSectorTimesMs[i];
        const bool current = !t.outLap && static_cast<int>(i) + 1 == t.currentSector;
        const bool runs = current && clock > 0.0;
        out.lit = done(i) || runs;
        out.time = done(i) ? formatSectorTime(ms) : runs ? formatSectorTime(running) : "--";
        out.fill = current && some(best) ? js::min(1.0, running / *best) : 0.0;
        out.tag = "S" + std::to_string(i + 1);
        if (!done(i))
            continue;
        if (some(best) && ms > *best + 0.5) {
            out.mark = Tone::Caution;
            out.tag += " +" + js::toFixed((ms - *best) / 1000.0, 2);
        } else {
            out.mark = t.race ? Tone::Gain : Tone::Best;
            out.tag += t.race ? " PB" : " best";
        }
    }
}

// TyreCell
void readTyres(const BladeInputs& t, BladeReadings& r) {
    constexpr std::array kCompounds{"Soft", "Med", "Hard", "Inter", "Wet"};
    r.compound = kCompounds[static_cast<std::size_t>(t.compound)];
    double worn = t.tyreWear[0];
    for (const double wear : t.tyreWear)
        worn = js::max(worn, wear);
    const double life = js::max(0.0, js::round(100.0 - worn));
    r.tyreLife = "Life " + js::text(life) + "%";
    r.tyreLifeTone = life < 25.0 ? Tone::Loss : life < 50.0 ? Tone::Caution : Tone::Slate;
    for (std::size_t i = 0; i < r.tyres.size(); i++) {
        const double temp = t.tyreTemps[i];
        r.tyres[i] = {.temp = formatTemperature(temp, t.temperature),
                      .heat = tyreHeatColour(temp, t.tyreWindow),
                      .outside = temp > t.tyreWindow[1] || temp < t.tyreWindow[0] - 25.0,
                      .flat = t.punctured[i]};
    }
}

// FuelCell
void readFuel(const BladeInputs& t, BladeReadings& r) {
    const std::optional<double> laps = fuelLapsLeft(t.fuel, t.fuelPerLap);
    std::optional<double> margin;
    if (laps && t.race && t.race->running && t.race->laps && *t.race->laps != 0)
        margin = *laps - js::max(0.0, *t.race->laps - (t.race->lap - 1 + t.race->progress));
    r.fuel = js::toFixed(t.fuel, 1);
    r.fuelShort = margin ? *margin < 0.0 : laps && *laps < 1.0;
    r.fuelLapsKnown = laps.has_value();
    r.fuelLaps = (laps ? js::toFixed(*laps, 1) : std::string("--")) + " laps";
    if (margin)
        r.fuelMargin = (*margin < 0.0 ? "\u2212" : "+") + js::toFixed(std::abs(*margin), 1);
    r.fuelMarginShort = margin && *margin < 0.0;
}

} // namespace

EnergyState energyStateOf(double power, double throttle, double brake, double speedKmh,
                          const BoostReading* boost) {
    constexpr double kIdle = 6.0;
    if (power > kIdle) {
        if (!boost)
            return EnergyState::Deploy;
        if (!boost->of2026)
            return boost->pushes ? EnergyState::Overtake : EnergyState::Deploy;
        return boost->overtakes() ? EnergyState::Overtake
               : boost->boosts    ? EnergyState::Boost
                                  : EnergyState::Deploy;
    }
    if (power < -kIdle)
        return brake > 0.08       ? EnergyState::Braking
               : throttle >= 0.95 ? EnergyState::SuperClip
               : throttle < 0.08  ? EnergyState::LiftCoast
                                  : EnergyState::Trickle;
    return throttle >= 0.95 && speedKmh > 150.0 ? EnergyState::Clipped : EnergyState::Neutral;
}

EnergyState HeldEnergy::update(EnergyState now, double milliseconds) {
    constexpr double kHeld = 220.0;
    if (!shown_ || now == *shown_) {
        shown_ = now;
        next_ = now;
    } else if (now != next_) {
        next_ = now;
        since_ = milliseconds;
    } else if (milliseconds - since_ >= kHeld) {
        shown_ = now;
    }
    return *shown_;
}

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

    // EnergyCell
    if (t.energy) {
        r.energy = BladeReadings::Energy{};
        BladeReadings::Energy& out = *r.energy;
        out.charge = js::text(js::round(t.energy->charge));
        out.bar = js::min(1.0, js::max(0.0, t.energy->charge / 100.0));
        out.tone = out.bar < 0.1 ? Tone::Loss : out.bar < 0.2 ? Tone::Caution : Tone::Info;
        out.title = t.energy->mode ? "ERS \u00b7 " + energyModeName(*t.energy->mode) : "ERS";
        using Look = BladeReadings::Energy::Look;
        using Overtake = BoostReading::Overtake;
        const BoostReading boost = t.energy->boost.value_or(BoostReading{});
        const auto say = [&out](const char* word, Tone tone, Look look) {
            out.word = word;
            out.wordTone = tone;
            out.look = look;
        };
        if (boost.overtake == Overtake::LowGrip)
            say("Low grip", Tone::Caution, Look::Text);
        else if (boost.overtakes())
            say("Overtake", Tone::Info, Look::Plate);
        else if (boost.on())
            say(boost.of2026 ? "Boost" : "Overtake", Tone::Info, Look::Plate);
        else if (boost.overtake == Overtake::Available)
            say("Overtake", Tone::Info, Look::Frame);
        else if (boost.overtake == Overtake::Locked)
            say("Overtake", Tone::Dim, Look::Crossed);
        else
            switch (t.energy->state) {
            case EnergyState::Neutral:
                break;
            case EnergyState::Boost:
            case EnergyState::Overtake:
            case EnergyState::Deploy:
                out.word = "Deploy";
                break;
            case EnergyState::Clipped:
                out.word = "Clip";
                out.wordTone = Tone::Caution;
                break;
            case EnergyState::Braking:
            case EnergyState::LiftCoast:
            case EnergyState::SuperClip:
            case EnergyState::Trickle:
                out.word = "Harvest";
                out.wordTone = Tone::Gain;
            }
    }

    readTyres(t, r);
    readFuel(t, r);
    // ElectronicsCell
    r.traction = aid(t.tractionLevel, t.tractionCuts);
    r.abs = aid(t.absLevel, t.absCuts);
    r.bias = dial(js::toFixed(t.brakeBias, 1));
    r.engineMap = dial(js::text(t.engineMap));

    // LapTiming
    readSectors(t, r);
    std::optional<double> sessionBest =
        t.bestLapTimeMs && *t.bestLapTimeMs > 0.0 ? t.bestLapTimeMs : std::optional<double>();
    if (t.race && t.race->best && *t.race->best > 0.0 && (!sessionBest || *t.race->best < *sessionBest))
        sessionBest = t.race->best;
    const bool bestIsSession = t.bestLapTimeMs && sessionBest && *t.bestLapTimeMs <= *sessionBest + 0.5;
    const std::optional<double> optimal = idealLapMs(t.bestSectorTimesMs);
    const std::optional<double> predicted =
        t.outLap ? std::nullopt
                 : predictedLapMs(t.deltaLapTimeMs ? t.deltaLapTimeMs : t.bestLapTimeMs, t.deltaS);
    r.lapClock = formatLapClock(t.currentLapTimeMs, t.outLap);
    r.lapInvalid = t.lapInvalid;
    r.tag = t.lapInvalid                               ? BladeReadings::Tag::Invalid
            : t.outLap && !t.race                      ? BladeReadings::Tag::OutLap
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
