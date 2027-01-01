#include "fingerprint.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/blade.hpp"
#include "hud/flap_words.hpp"
#include "hud/hud_format.hpp"
#include "sim/lap_delta.hpp"
#include "sim/rev_range.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

#include "hud_reference.inc"

using namespace lcd;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kNone = -1e300;

/// UTF-8 to the UTF-16 code units JavaScript's strings hold (every character here is in the BMP)
std::vector<double> textOf(const std::string& s) {
    std::vector<double> units;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        unsigned code = c;
        std::size_t extra = 0;
        if (c >= 0xe0) {
            code = c & 0x0fu;
            extra = 2;
        } else if (c >= 0xc0) {
            code = c & 0x1fu;
            extra = 1;
        }
        for (std::size_t k = 1; k <= extra; k++)
            code = (code << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3fu);
        units.push_back(code);
        i += extra + 1;
    }
    units.insert(units.begin(), static_cast<double>(units.size()));
    return units;
}

std::vector<double> operator+(std::vector<double> a, const std::vector<double>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

std::string bladeLine(const hud::BladeReadings& r);
std::string nameOf(hud::Tone tone);
std::string cellsLine(const hud::BladeReadings& r);

/// The tool's made-up inputs, drawn in its order (C++ leaves the order of a call's arguments open: each is drawn
/// into a variable first)
struct Cases {
    Inputs in;

    bool chance(double share) { return in.within(0.0, 1.0) < share; }

    std::optional<double> lapMs() {
        const double pick = in.within(0.0, 1.0);
        if (pick < 0.05)
            return std::nullopt;
        if (pick < 0.1)
            return in.around(-5000.0, 5000.0);
        if (pick < 0.15)
            return in.within(0.0, 3.0) * 3'600'000.0;
        if (pick < 0.2) {
            const double seconds = js::round(in.within(0.0, 200.0));
            constexpr double ends[] = {0.0, 0.5, 999.5, 999.9999};
            return seconds * 1000.0 + ends[static_cast<std::size_t>(std::floor(in.within(0.0, 4.0)))];
        }
        return in.around(0.0, 300'000.0);
    }

    double deltaS(std::uint32_t i) {
        const double pick = in.within(0.0, 1.0);
        if (pick < 0.25)
            return in.at(i);
        if (pick < 0.4)
            return (js::round(in.within(-20000.0, 20000.0)) + 0.5) / 1000.0;
        if (pick < 0.5)
            return js::round(in.within(-200.0, 200.0)) / 16.0;
        if (pick < 0.6) {
            constexpr double edges[] = {9.9995, 9.9996, 99.995, 99.96, 999.9, 999.95,
                                        1000.0, -0.0005, 0.0004999, 1e21, -1e21, 5e-7};
            return edges[static_cast<std::size_t>(std::floor(in.within(0.0, 12.0)))];
        }
        return in.around(-3.0, 3.0);
    }

    std::vector<double> toFixedCase(std::uint32_t i) {
        const int digits = static_cast<int>(std::floor(in.within(0.0, 21.0)));
        const double pick = in.within(0.0, 1.0);
        double x = 0.0;
        if (pick < 0.4) {
            x = in.at(i);
        } else if (pick < 0.7) {
            const double whole = js::round(in.within(-1e6, 1e6)) + 0.5;
            x = whole / js::pow(2.0, std::floor(in.within(0.0, 12.0)));
        } else if (pick < 0.85) {
            x = in.around(-1e21, 1e21);
        } else {
            const double unit = in.around(-1.0, 1.0);
            x = unit * js::pow(10.0, std::floor(in.within(-8.0, 22.0)));
        }
        return textOf(js::toFixed(x, digits));
    }

    /// As the tool's: the Blade over made-up values
    std::vector<double> bladeCase(std::uint32_t i) {
        hud::BladeInputs t;
        t.speedKmh = chance(0.1) ? in.at(i) : in.around(-5.0, 380.0);
        t.gear = std::floor(in.within(-1.0, 9.0));
        const double start = in.around(3000.0, 8000.0);
        const double full = chance(0.05) ? start : start + in.within(100.0, 2000.0);
        if (chance(0.1))
            t.rpm = in.at(i);
        else if (chance(0.5))
            t.rpm = js::round(in.within(0.0, 9000.0));
        else
            t.rpm = in.around(start - 1000.0, full + 500.0);
        t.revRange = {start, full};
        t.deltaS = chance(0.15) ? std::nullopt : std::optional(deltaS(i));
        t.currentLapTimeMs = lapMs().value_or(0.0);
        t.outLap = chance(0.2);
        t.lastLapTimeMs = lapMs();
        t.bestLapTimeMs = chance(0.3) ? t.lastLapTimeMs : lapMs();
        t.lastLapValid = chance(0.7);
        t.lapInvalid = chance(0.15);
        for (auto& s : t.bestSectorTimesMs) {
            if (chance(0.1))
                s = std::nullopt;
            else if (chance(0.1))
                s = in.around(-10.0, 10.0);
            else
                s = in.around(0.0, 60000.0);
        }
        const std::string line = bladeLine(hud::bladeReadings(t));
        // LCD_BLADE_LINES=1: each line on stderr, to set beside the tool's (`BLADE_LINES=1`)
        if (std::getenv("LCD_BLADE_LINES"))
            std::fprintf(stderr, "%u %s\n", i, line.c_str());
        return textOf(line);
    }

    double tyreTemp() {
        constexpr std::array edges{60.0, 85.0, 95.0, 105.0, 110.0, 115.0, 125.0, 45.0};
        return chance(0.1) ? edges[static_cast<std::size_t>(std::floor(in.within(0.0, 8.0)))]
                           : in.around(10.0, 160.0);
    }
    double tyreWear() {
        constexpr std::array edges{50.0, 50.5, 75.0, 75.4, 100.0, 130.0};
        if (chance(0.1))
            return edges[static_cast<std::size_t>(std::floor(in.within(0.0, 6.0)))];
        const double worn = in.around(0.0, 100.0);
        return worn * (chance(0.5) ? 0.4 : 1.0);
    }
    std::optional<double> nearTo(double sector) {
        if (chance(0.15))
            return std::nullopt;
        if (chance(0.1))
            return sector;
        return chance(0.3) ? sector + in.within(-2.0, 2.0) : in.around(5000.0, 60000.0);
    }

    /// As the tool's: a hybrid's energy cell
    std::vector<double> energyCase() {
        constexpr std::array kEdges{0.0, 9.99, 10.0, 19.99, 20.0, 100.0};
        hud::BladeInputs t;
        t.revRange = {4000.0, 6000.0};
        hud::BladeInputs::Energy& energy = t.energy.emplace();
        energy.charge =
            chance(0.1) ? kEdges[static_cast<std::size_t>(in.within(0.0, 6.0))] : in.within(-3.0, 104.0);
        const double power = chance(0.3) ? in.within(-8.0, 8.0) : in.within(-250.0, 250.0);
        double throttle = 1.0;
        if (!chance(0.4)) {
            throttle = in.within(0.0, 1.0);
            throttle *= chance(0.3) ? 0.15 : 1.0;
        }
        const double brake = chance(0.5) ? 0.0 : in.within(0.0, 0.3);
        energy.state = hud::energyStateOf(power, throttle, brake, in.within(0.0, 300.0));
        const hud::BladeReadings::Energy out = *hud::bladeReadings(t).energy;
        return textOf("ERS|" + out.charge + "|" + out.word + "|" +
                      (out.word.empty() ? "" : nameOf(out.wordTone)) + "|" + nameOf(out.tone) + "|" +
                      js::toFixed(out.bar, 3));
    }
    /// As the tool's: a single-seater's flaps, boost and overtake mode
    std::vector<double> boostCase() {
        using Overtake = BoostReading::Overtake;
        const bool of2026 = chance(0.6);
        const bool racing = chance(0.7);
        const bool lowGrip = chance(0.15);
        const bool earned = chance(0.6);
        const bool inUse = racing && earned && !lowGrip && chance(0.5);
        constexpr std::array kPowers{-90.0, 0.0, 90.0};
        const double power = kPowers[static_cast<std::size_t>(in.within(0.0, 3.0))];
        const double throttle = chance(0.5) ? 1.0 : 0.5;
        DriveState::FlapReading flaps;
        flaps.onStraights = of2026;
        flaps.open = chance(0.3);
        BoostReading boost;
        boost.of2026 = of2026;
        boost.pushes = chance(0.4);
        if (of2026) {
            boost.boosts = chance(0.4);
            boost.lowGrip = lowGrip;
            const bool byItself = inUse && chance(0.5);
            boost.overtake = lowGrip    ? Overtake::LowGrip
                             : !racing  ? Overtake::None
                             : byItself ? Overtake::ByItself
                             : inUse    ? Overtake::On
                             : earned   ? Overtake::Available
                                        : Overtake::Locked;
        }
        flaps.available = chance(0.5);
        flaps.queued = chance(0.3);
        constexpr std::array kModes{EnergyMode::Charge, EnergyMode::LiftAndCoast, EnergyMode::Balanced,
                                    EnergyMode::Race, EnergyMode::Push};
        const EnergyMode mode = kModes[static_cast<std::size_t>(in.within(0.0, 5.0))];

        hud::BladeInputs t;
        t.revRange = {4000.0, 6000.0};
        const hud::EnergyState state = hud::energyStateOf(power, throttle, 0.0, 200.0, &boost);
        t.energy = {50.0, state, boost, mode};
        const hud::BladeReadings::Energy cell = *hud::bladeReadings(t).energy;
        const hud::FlapReadout now = hud::flapReadout(flaps);
        constexpr std::array kStates{"neutral", "deploy",  "braking", "liftCoast", "superclip",
                                     "trickle", "clipped", "boost",   "overtake"};
        constexpr std::array kOvertakes{"", "on", "auto", "available", "locked", "lowGrip"};
        constexpr std::array kLooks{"text", "plate", "frame", "crossed"};
        std::string line = now.label;
        const auto add = [&line](const std::string& text) { line += "|" + text; };
        const auto yes = [&add](bool is) { add(is ? "true" : "false"); };
        yes(now.open);
        yes(now.armed);
        yes(now.queued);
        yes(now.onStraights);
        yes(boost.on());
        add(kOvertakes[static_cast<std::size_t>(boost.overtake)]);
        yes(boost.lowGrip);
        add(kStates[static_cast<std::size_t>(state)]);
        const auto notice = [](const hud::FlapNotice& n) {
            constexpr std::array kVariants{"solid", "outline", "soft"};
            constexpr std::array kIcons{"drsOpen", "drsClosed", "overtake"};
            return n.badge + "/" + n.text + (n.look == hud::FlapNotice::Look::Soft ? "/neutral/" : "/info/") +
                   kVariants[static_cast<std::size_t>(n.look)] + "/" +
                   kIcons[static_cast<std::size_t>(n.icon)];
        };
        using Kind = DrivenCar::FlapWord::Kind;
        add(of2026 ? "" : notice(hud::flapNotice({.kind = Kind::Zone, .zone = "DRS 2", .earned = earned})));
        add(of2026 ? notice(hud::flapNotice({.kind = Kind::Straight})) : "");
        add(of2026 ? notice(hud::flapNotice({.kind = Kind::Overtake, .earned = earned})) : "");
        add(notice(hud::queuedNotice(of2026)));
        add(cell.title);
        add(cell.word);
        add(cell.word.empty() ? "" : kLooks[static_cast<std::size_t>(cell.look)]);
        return textOf(line);
    }
    std::vector<double> heldCase() {
        constexpr std::array kPowers{-90.0, 0.0, 90.0};
        hud::HeldEnergy held;
        double now = in.within(0.0, 1000.0);
        double power = 0.0;
        double throttle = 0.0;
        double brake = 0.0;
        std::vector<double> out;
        for (int i = 0; i < 60; i++) {
            now += in.within(5.0, 120.0);
            if (chance(0.4)) {
                power = kPowers[static_cast<std::size_t>(in.within(0.0, 3.0))];
                throttle = chance(0.5) ? 1.0 : 0.5 * std::floor(in.within(0.0, 2.0));
                brake = chance(0.3) ? 0.5 : 0.0;
            }
            out.push_back(
                static_cast<double>(held.update(hud::energyStateOf(power, throttle, brake, 200.0), now)));
        }
        return out;
    }

    /// As the tool's: the Blade's sectors, tyres, fuel and electronics over made-up values
    std::vector<double> cellsCase(std::uint32_t i) {
        hud::BladeInputs t;
        t.revRange = {4000.0, 6000.0};
        for (double& temp : t.tyreTemps)
            temp = tyreTemp();
        for (double& wear : t.tyreWear)
            wear = tyreWear();
        t.tyreWindow[0] = js::round(in.within(60.0, 90.0));
        t.tyreWindow[1] = t.tyreWindow[0] + js::round(in.within(5.0, 40.0));
        const bool damaged = chance(0.3);
        for (bool& flat : t.punctured)
            flat = chance(0.3) && damaged;
        t.compound = static_cast<CompoundSlot>(std::floor(in.within(0.0, 5.0)));
        t.fuel = chance(0.1) ? 0.0 : in.around(0.0, 90.0);
        if (!chance(0.3))
            t.fuelPerLap = chance(0.1) ? 0.01 : in.within(0.4, 4.0);
        t.currentLapTimeMs = lapMs().value_or(0.0);
        t.outLap = chance(0.15);
        t.currentSector = static_cast<int>(std::floor(in.within(1.0, 4.0)));
        for (double& sector : t.sectorTimesMs)
            sector = chance(0.1) ? 0.0 : in.around(5000.0, 60000.0);
        for (std::size_t k = 0; k < 3; k++)
            t.bestSectorTimesMs[k] = nearTo(t.sectorTimesMs[k]);
        t.bestLapTimeMs = lapMs();
        const bool raced = chance(0.5);
        hud::BladeInputs::Race race;
        if (!chance(0.2))
            race.best = t.bestLapTimeMs && chance(0.4) ? *t.bestLapTimeMs + in.within(-2.0, 2.0)
                                                       : in.around(60000.0, 200000.0);
        race.running = chance(0.8);
        if (!chance(0.2))
            race.laps = static_cast<int>(std::floor(in.within(1.0, 30.0)));
        race.lap = static_cast<int>(std::floor(in.within(1.0, race.laps.value_or(10) + 1.0)));
        race.progress = in.within(0.0, 1.0);
        if (raced)
            t.race = race;
        t.tractionLevel = chance(0.3) ? 0.0 : std::floor(in.within(1.0, 13.0));
        t.absLevel = chance(0.3) ? 0.0 : std::floor(in.within(1.0, 13.0));
        t.brakeBias = in.around(40.0, 70.0);
        t.engineMap = std::floor(in.within(1.0, 13.0));
        t.tractionCuts = chance(0.3);
        t.absCuts = chance(0.3);
        const std::string line = cellsLine(hud::bladeReadings(t));
        if (std::getenv("LCD_BLADE_LINES"))
            std::fprintf(stderr, "%u %s\n", i, line.c_str());
        return textOf(line);
    }

    std::vector<double> trackerCase() {
        const double length = std::floor(in.within(200.0, 6000.0));
        const double given = in.within(0.0, 1.0) < 0.02 ? in.around(-10.0, 300.0) : length;
        LapDeltaTracker tracker(given);
        std::vector<double> out;
        double lapCount = std::floor(in.within(0.0, 3.0));
        double lapMs = 0.0;
        double s = in.within(0.0, length);
        std::optional<double> best;
        std::optional<double> last;
        std::uint64_t runId = 0;
        const double pace = in.within(20.0, 90.0);
        const auto steps = static_cast<int>(std::floor(in.within(50.0, 1500.0)));
        for (int k = 0; k < steps; k++) {
            const double frame = in.within(0.004, 0.05) * 1000.0;
            const double speed = pace * in.within(0.6, 1.4);
            lapMs += frame;
            s += (speed * frame) / 1000.0;
            if (chance(0.002))
                s -= in.within(0.0, 200.0);
            if (chance(0.002))
                s += in.within(0.0, 400.0);
            if (s >= length) {
                s -= length;
                last = chance(0.1) ? std::nullopt : std::optional(lapMs);
                if (last && (!best || *last < *best) && chance(0.9))
                    best = last;
                lapCount++;
                lapMs = 0.0;
            }
            if (chance(0.001)) {
                runId++;
                s = in.within(0.0, length);
            }
            if (chance(0.0005))
                tracker.reset();
            LapSample sample;
            sample.lapCount = chance(0.001) ? kNaN : lapCount;
            sample.lastLapTimeMs = last;
            sample.bestLapTimeMs = chance(0.01) ? std::nullopt : best;
            sample.trackDistanceM = chance(0.003) ? in.around(-50.0, length + 50.0) : s;
            sample.currentLapTimeMs = chance(0.003) ? in.around(-10.0, 10.0) : lapMs;
            sample.runId = runId;
            tracker.update(sample);
            const std::optional<double> d = tracker.delta(sample.trackDistanceM, sample.currentLapTimeMs);
            const double at = in.around(-20.0, length + 20.0);
            const std::optional<double> ref = tracker.referenceTimeMs(at);
            const double from = in.around(-10.0, length);
            const double to = in.around(-10.0, length);
            const std::optional<double> gap = tracker.referenceGapS(from, to, length);
            out.push_back(d.value_or(kNone));
            out.push_back(ref.value_or(kNone));
            out.push_back(gap.value_or(kNone));
            out.push_back(tracker.hasReference() ? 1.0 : 0.0);
        }
        return out;
    }
};

/// A tone as the web's markup names it: its text-lc-<name> class (none for the plain chalk), or a light's colour
std::string nameOf(hud::Tone tone) {
    switch (tone) {
    case hud::Tone::Chalk:
        return "";
    case hud::Tone::Slate:
        return "slate";
    case hud::Tone::Gain:
        return "gain";
    case hud::Tone::Loss:
        return "loss";
    case hud::Tone::Best:
        return "best";
    case hud::Tone::Caution:
        return "caution";
    case hud::Tone::Red:
        return "crimson";
    case hud::Tone::Green:
        return "green";
    case hud::Tone::Yellow:
        return "amber";
    case hud::Tone::Info:
        return "info";
    case hud::Tone::Dim:
        return "dim";
    case hud::Tone::Shift:
        break;
    }
    return "cyan";
}

/// The readings as the tool reads them out of the web's HTML (`bladeLine` in tools/hud-reference.ts)
std::string bladeLine(const hud::BladeReadings& r) {
    using Tag = hud::BladeReadings::Tag;
    std::vector<std::string> parts{r.speed, r.speedUnit, r.gear, r.shift ? "cyan" : "volt"};
    std::string lights;
    for (std::size_t k = 0; k < r.ledOn.size(); k++)
        lights += (k ? "," : "") + (r.ledOn[k] ? nameOf(r.ledTone[k]) : std::string("off"));
    parts.insert(parts.end(), {lights, lights, r.delta, nameOf(r.deltaTone)});
    parts.push_back(r.deltaBar > 0.0 ? (r.deltaGaining ? "right:gain:" : "left:loss:") + js::toFixed(r.deltaBar, 3)
                                     : "none");
    parts.insert(parts.end(), {r.rpm, r.rpmTone == hud::Tone::Chalk ? "chalk" : nameOf(r.rpmTone),
                               js::toFixed(r.rpmBar, 3), r.lapClock, r.lapInvalid ? "loss" : ""});
    switch (r.tag) {
    case Tag::Invalid:
        parts.insert(parts.end(), {"mark/Invalid", "loss"});
        break;
    case Tag::OutLap:
        parts.insert(parts.end(), {"/Out lap", "slate"});
        break;
    case Tag::OnPb:
        parts.insert(parts.end(), {"up/On a PB", "gain"});
        break;
    case Tag::None:
        parts.insert(parts.end(), {"/\u00a0", "slate"});
        break;
    }
    const char* trend = r.predictedTrend > 0 ? "up" : r.predictedTrend < 0 ? "down" : "";
    parts.insert(parts.end(), {(r.lastMark ? "mark/" : "/") + r.last, r.lastInvalid ? "loss" : "", "/" + r.best,
                               nameOf(r.bestTone), "/" + r.optimal, r.optimalKnown ? "" : "slate",
                               trend + ("/" + r.predicted), nameOf(r.predictedTone)});
    std::string line;
    for (std::size_t k = 0; k < parts.size(); k++)
        line += (k ? "|" : "") + parts[k];
    return line;
}

/// The rest of them (`cellsLine` there)
std::string cellsLine(const hud::BladeReadings& r) {
    using Tag = hud::BladeReadings::Tag;
    std::vector<std::string> parts;
    for (const hud::BladeReadings::Sector& s : r.sectors) {
        parts.insert(parts.end(), {s.time, s.lit ? "" : "dim", s.tag, s.mark ? nameOf(*s.mark) : ""});
        const std::string fill = js::toFixed(s.fill, 3);
        parts.push_back(fill == "0.000" ? "none" : fill);
    }
    parts.push_back(nameOf(r.bestTone));
    parts.push_back(r.tag == Tag::OutLap ? "/Out lap" : r.tag == Tag::OnPb ? "up/On a PB" : "/\u00a0");
    parts.insert(parts.end(), {r.compound, r.tyreLife, nameOf(r.tyreLifeTone)});
    for (const hud::BladeReadings::Tyre& tyre : r.tyres) {
        const std::string heat = tyre.flat ? "var(--color-lc-loss)" : hud::cssText(tyre.heat);
        parts.insert(parts.end(),
                     {tyre.flat ? "flat" : tyre.temp, tyre.flat || tyre.outside ? heat : "", heat});
    }
    parts.insert(parts.end(),
                 {r.fuel, r.fuelShort ? "loss" : "", r.fuelLaps, r.fuelLapsKnown ? "" : "slate", r.fuelMargin,
                  r.fuelMargin.empty() ? ""
                  : r.fuelMarginShort  ? "loss"
                                       : "gain"});
    const std::pair<const char*, const hud::BladeReadings::Dial*> dials[] = {
        {"TC", &r.traction}, {"ABS", &r.abs}, {"Bias", &r.bias}, {"Map", &r.engineMap}};
    for (const auto& [name, dial] : dials)
        parts.insert(parts.end(),
                     {name, dial->working ? "working" : "", dial->value, dial->off ? "slate" : ""});
    std::string line;
    for (std::size_t k = 0; k < parts.size(); k++)
        line += (k ? "|" : "") + parts[k];
    return line;
}

using Made = std::function<std::vector<double>(Cases&, std::uint32_t)>;

std::vector<std::pair<std::string, Made>> made() {
    return {
        {"text", [](Cases& c, std::uint32_t i) { return textOf(js::text(c.in.at(i))); }},
        {"textSpecial",
         [](Cases& c, std::uint32_t) {
             const double pick = c.in.within(0.0, 1.0);
             double x = 0.0;
             if (pick < 0.5) {
                 const double unit = c.in.around(-1.0, 1.0);
                 x = unit * js::pow(10.0, std::floor(c.in.within(-10.0, 25.0)));
             } else {
                 const double whole = js::round(c.in.around(-1e6, 1e6));
                 x = whole * js::pow(10.0, std::floor(c.in.within(-3.0, 22.0)));
             }
             return textOf(js::text(x));
         }},
        {"toFixed", [](Cases& c, std::uint32_t i) { return c.toFixedCase(i); }},
        {"formatLapTime", [](Cases& c, std::uint32_t) { return textOf(hud::formatLapTime(c.lapMs())); }},
        {"formatLapClock",
         [](Cases& c, std::uint32_t) {
             const std::optional<double> ms = c.lapMs();
             const bool outLap = c.chance(0.2);
             return textOf(hud::formatLapClock(ms.value_or(0.0), outLap));
         }},
        {"formatDelta",
         [](Cases& c, std::uint32_t i) {
             const double d = c.deltaS(i);
             const int digits = static_cast<int>(std::floor(c.in.within(0.0, 6.0)));
             return textOf(hud::formatDelta(d, digits));
         }},
        {"deltaDigits",
         [](Cases& c, std::uint32_t i) {
             const double d = c.deltaS(i);
             const int digits = static_cast<int>(std::floor(c.in.within(1.0, 5.0)));
             return std::vector<double>{static_cast<double>(hud::deltaDigits(d, digits))};
         }},
        {"formatDeltaFit",
         [](Cases& c, std::uint32_t i) {
             const double d = c.deltaS(i);
             const int digits = static_cast<int>(std::floor(c.in.within(1.0, 5.0)));
             return textOf(hud::formatDeltaFit(d, digits));
         }},
        {"formatSpeed",
         [](Cases& c, std::uint32_t i) {
             double kmh = 0.0;
             if (c.chance(0.2))
                 kmh = c.in.at(i);
             else if (c.chance(0.2))
                 kmh = js::round(c.in.within(-100.0, 400.0)) + 0.5;
             else
                 kmh = c.in.around(-20.0, 400.0);
             return textOf(hud::formatSpeed(kmh, hud::SpeedUnit::Kmh)) +
                    textOf(hud::formatSpeed(kmh, hud::SpeedUnit::Mph));
         }},
        {"gearLabel",
         [](Cases& c, std::uint32_t i) {
             const double gear = c.chance(0.3) ? c.in.at(i) : std::floor(c.in.within(-2.0, 9.0));
             return textOf(hud::gearLabel(gear));
         }},
        {"idealLapMs",
         [](Cases& c, std::uint32_t) {
             const auto sector = [&]() -> std::optional<double> {
                 if (c.chance(0.1))
                     return std::nullopt;
                 if (c.chance(0.1))
                     return c.in.around(-10.0, 10.0);
                 return c.in.around(0.0, 60000.0);
             };
             std::array<std::optional<double>, 3> sectors;
             for (auto& s : sectors)
                 s = sector();
             return std::vector<double>{hud::idealLapMs(sectors).value_or(kNone)};
         }},
        {"predictedLapMs",
         [](Cases& c, std::uint32_t i) {
             std::optional<double> best;
             if (c.chance(0.1))
                 best = std::nullopt;
             else if (c.chance(0.05))
                 best = 0.0;
             else if (c.chance(0.05))
                 best = kNaN;
             else
                 best = c.in.around(0.0, 200000.0);
             const std::optional<double> d = c.chance(0.1) ? std::nullopt : std::optional(c.deltaS(i));
             return std::vector<double>{hud::predictedLapMs(best, d).value_or(kNone)};
         }},
        {"revLeds",
         [](Cases& c, std::uint32_t i) {
             const double count = c.chance(0.2) ? std::floor(c.in.within(1.0, 21.0)) : 8.0;
             const double start = c.in.around(0.0, 15000.0);
             const double full = c.chance(0.05) ? start : start + c.in.around(-500.0, 3000.0);
             const double rpm = c.chance(0.1) ? c.in.at(i) : c.in.around(0.0, 18000.0);
             const RevLeds leds = revLeds(rpm, {start, full}, count);
             const double at = c.chance(0.1) ? c.in.at(i) : std::floor(c.in.within(-1.0, count + 1.0));
             return std::vector<double>{leds.lit, leds.atShift ? 1.0 : 0.0,
                                        static_cast<double>(revLedBand(at, count))};
         }},
        {"lapDeltaTracker",
         [](Cases& c, std::uint32_t i) { return i % 250 == 0 ? c.trackerCase() : std::vector<double>{}; }},
        {"blade",
         [](Cases& c, std::uint32_t i) { return i % 10 == 0 ? c.bladeCase(i) : std::vector<double>{}; }},
        {"bladeEnergy",
         [](Cases& c, std::uint32_t i) { return i % 10 == 0 ? c.energyCase() : std::vector<double>{}; }},
        {"heldEnergy",
         [](Cases& c, std::uint32_t i) { return i % 10 == 0 ? c.heldCase() : std::vector<double>{}; }},
        {"bladeBoost",
         [](Cases& c, std::uint32_t i) { return i % 50 == 0 ? c.boostCase() : std::vector<double>{}; }},
        {"bladeCells",
         [](Cases& c, std::uint32_t i) { return i % 10 == 0 ? c.cellsCase(i) : std::vector<double>{}; }},
    };
}

} // namespace

TEST_CASE("the HUD writes and works out what the web version's does") {
    const auto list = made();
    CHECK(list.size() == std::size(kReferences));
    for (const Reference& reference : kReferences) {
        INFO(reference.name);
        const auto found =
            std::find_if(list.begin(), list.end(), [&](const auto& f) { return f.first == reference.name; });
        REQUIRE(found != list.end());
        Cases cases;
        Fingerprint print;
        for (std::uint32_t i = 0; i < kReferenceCount; i++)
            for (const double v : found->second(cases, i))
                print.add(v);
        CHECK(print.matches(reference));
    }
}

TEST_CASE("a word about the moving wing stands for a moment, a kept press while it is kept") {
    hud::FlapNotices notices;
    std::optional<DriveState::FlapReading> flaps;
    CHECK_FALSE(notices.update(flaps, 0.0));
    flaps = DriveState::FlapReading{};
    CHECK_FALSE(notices.update(flaps, 0.0));
    flaps->word = DrivenCar::FlapWord{};
    flaps->word->zone = "DRS 1";
    flaps->word->earned = true;
    flaps->word->count = 1;
    REQUIRE(notices.update(flaps, 1000.0));
    CHECK(notices.update(flaps, 3499.0)->badge == "DRS 1");
    CHECK_FALSE(notices.update(flaps, 3500.0));
    flaps->queued = true;
    CHECK(notices.update(flaps, 9000.0)->text == "Queued");
    flaps->open = true;
    CHECK_FALSE(notices.update(flaps, 9100.0));
    flaps->word->count = 2;
    CHECK(notices.update(flaps, 9200.0)->text == "DRS enabled");
}

TEST_CASE("numbers are written as JavaScript writes them") {
    CHECK(js::text(0.1) == "0.1");
    CHECK(js::text(-0.0) == "0");
    CHECK(js::text(1e21) == "1e+21");
    CHECK(js::text(123456789012345680000.0) == "123456789012345680000");
    CHECK(js::text(5e-7) == "5e-7");
    CHECK(js::text(0.000001) == "0.000001");
    CHECK(js::text(-1.5e-10) == "-1.5e-10");
    // A tie goes to the larger, where printf would take the even one
    CHECK(js::toFixed(1.0625, 3) == "1.063");
    CHECK(js::toFixed(0.125, 2) == "0.13");
    CHECK(js::toFixed(2.5, 0) == "3");
    CHECK(js::toFixed(-2.5, 0) == "-3");
    // Not a tie: 1.005 is a little less than it looks
    CHECK(js::toFixed(1.005, 2) == "1.00");
    CHECK(js::toFixed(-0.0004, 3) == "-0.000");
    CHECK(js::toFixed(-0.0, 2) == "0.00");
    CHECK(js::toFixed(9.9999, 3) == "10.000");
    CHECK(js::toFixed(1e21, 2) == "1e+21");
    CHECK(js::toFixed(kNaN, 2) == "NaN");
}

TEST_CASE("the Blade layout's readings follow its parts") {
    hud::BladeInputs t;
    t.speedKmh = 187.5;
    t.gear = 4;
    t.rpm = 6400;
    t.revRange = {5800.0, 7000.0};
    t.currentLapTimeMs = 61234.5;
    t.lastLapTimeMs = 83456.0;
    t.bestLapTimeMs = 82001.0;
    t.deltaS = -0.4567;
    hud::BladeReadings r = hud::bladeReadings(t);
    CHECK(r.speed == "188");
    CHECK(r.speedUnit == "km/h");
    CHECK(r.gear == "4");
    CHECK(!r.shift);
    // (6400 - 5800) / 1200 × 8 = 4 lit, the first green, then yellow
    CHECK(r.ledOn == std::array<bool, 8>{true, true, true, true, false, false, false, false});
    CHECK(r.ledTone[2] == hud::Tone::Green);
    CHECK(r.ledTone[3] == hud::Tone::Yellow);
    CHECK(r.ledTone[6] == hud::Tone::Red);
    CHECK(r.ledTone[7] == hud::Tone::Shift);
    CHECK(r.delta == "\u22120.457");
    CHECK(r.deltaTone == hud::Tone::Gain);
    CHECK(r.deltaGaining);
    CHECK(r.deltaBar == doctest::Approx(0.4567));
    CHECK(r.rpm == "6400");
    // 6400 of 7000 is past 86 %: amber
    CHECK(r.rpmTone == hud::Tone::Caution);
    CHECK(r.lapClock == "1:01.234");
    CHECK(r.tag == hud::BladeReadings::Tag::OnPb);
    CHECK(r.last == "1:23.456");
    CHECK(r.best == "1:22.001");
    CHECK(r.bestTone == hud::Tone::Best);
    CHECK(r.optimal == "-:--.---");
    CHECK(!r.optimalKnown);
    CHECK(r.predicted == "1:21.544");
    // To a best kept from another day: the lap foretold follows that one
    t.deltaLapTimeMs = *t.bestLapTimeMs - 1000.0;
    CHECK(bladeReadings(t).predicted == "1:20.544");
    t.deltaLapTimeMs.reset();
    CHECK(r.predictedTone == hud::Tone::Gain);
    CHECK(r.predictedTrend == 1);

    // At the shift point everything turns the shift colour; the revs' bar goes amber, then red, short of it
    t.rpm = 7000;
    r = hud::bladeReadings(t);
    CHECK(r.shift);
    CHECK(r.ledOn == std::array<bool, 8>{true, true, true, true, true, true, true, true});
    CHECK(r.ledTone[0] == hud::Tone::Shift);
    CHECK(r.rpmTone == hud::Tone::Shift);
    t.rpm = 6580;
    CHECK(hud::bladeReadings(t).rpmTone == hud::Tone::Red);
    t.rpm = 6020;
    CHECK(hud::bladeReadings(t).rpmTone == hud::Tone::Caution);
    t.rpm = 6000;
    CHECK(hud::bladeReadings(t).rpmTone == hud::Tone::Chalk);

    // Out of the box: the clock holds, no delta, no prediction; a lap that won't count says so first
    t.outLap = true;
    t.deltaS.reset();
    r = hud::bladeReadings(t);
    CHECK(r.lapClock == "0:00.000");
    CHECK(r.tag == hud::BladeReadings::Tag::OutLap);
    CHECK(r.delta == "--.---");
    CHECK(r.deltaTone == hud::Tone::Slate);
    CHECK(r.deltaBar == 0.0);
    CHECK(r.predicted == "-:--.---");
    CHECK(r.predictedTone == hud::Tone::Slate);
    t.lapInvalid = true;
    CHECK(hud::bladeReadings(t).tag == hud::BladeReadings::Tag::Invalid);

    // Losing time; a tiny delta draws no bar; reverse, neutral; every best sector known
    t = {};
    t.deltaS = 0.003;
    t.bestLapTimeMs = 90000.0;
    t.bestSectorTimesMs = {30000.0, 29000.0, 30500.0};
    t.gear = -1;
    t.lastLapValid = false;
    r = hud::bladeReadings(t);
    CHECK(r.delta == "+0.003");
    CHECK(r.deltaTone == hud::Tone::Loss);
    CHECK(r.deltaBar == 0.0);
    CHECK(r.tag == hud::BladeReadings::Tag::None);
    CHECK(r.predictedTone == hud::Tone::Loss);
    CHECK(r.predictedTrend == -1);
    CHECK(r.optimal == "1:29.500");
    CHECK(r.optimalKnown);
    CHECK(r.gear == "R");
    CHECK(r.lastInvalid);
    t.gear = 0;
    CHECK(hud::bladeReadings(t).gear == "N");
    t.bestLapTimeMs.reset();
    CHECK(hud::bladeReadings(t).bestTone == hud::Tone::Slate);
}
