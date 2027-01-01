// What the HUD's layouts share against what the web version's Trackside and Minimal show of the same made-up
// cars and races (tests/layout_parts_reference.inc, from tools/layouts-reference.ts)
#include "core/js_text.hpp"
#include "fingerprint.hpp"
#include "hud/layout_parts.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace lcd;
using namespace lcd::hud;

namespace {

#include "layout_parts_reference.inc"

constexpr double kLength = 1000.0;

class Made {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    int pick(double n) { return static_cast<int>(in.within(0.0, n)); }
    Inputs in;
};

std::string joined(const std::vector<std::string>& words, const char* between = "|") {
    std::string out;
    for (std::size_t i = 0; i < words.size(); i++)
        out += (i > 0 ? between : "") + words[i];
    return out;
}

void addText(Fingerprint& print, const std::string& text) {
    if (std::getenv("LCD_LINES") != nullptr)
        std::cerr << text << '\n';
    print.add(static_cast<double>(text.size()));
    for (const char c : text)
        print.add(static_cast<unsigned char>(c));
}

/// The web's name of a colour
std::string colour(Tone tone) {
    switch (tone) {
    case Tone::Chalk:
        return "chalk";
    case Tone::Slate:
        return "slate";
    case Tone::Gain:
        return "gain";
    case Tone::Loss:
        return "loss";
    case Tone::Best:
        return "best";
    case Tone::Caution:
        return "caution";
    case Tone::Red:
        return "crimson";
    case Tone::Green:
        return "green";
    case Tone::Yellow:
        return "amber";
    case Tone::Dim:
        return "dim";
    case Tone::Shift:
    case Tone::Info:
        break;
    }
    return "cyan";
}

} // namespace

TEST_CASE("the session's strip says what the web version's does") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const double seconds =
            made.pick(3.0) == 0 ? made.in.within(3000.0, 9000.0) : made.in.within(0.0, 4000.0);
        const bool racing = made.chance(0.8);
        RaceState race;
        race.lap = 1 + made.pick(6.0);
        race.laps = 1 + made.pick(6.0);
        race.phase = std::array{RaceState::Phase::Lights, RaceState::Phase::Racing, RaceState::Phase::Racing,
                                RaceState::Phase::Finished}[static_cast<std::size_t>(made.pick(4.0))];
        const int flag = made.pick(6.0);
        const int mine = made.pick(4.0);
        const int leaderLap = race.lap + made.pick(2.0);
        const bool finished = race.phase == RaceState::Phase::Finished;
        RaceState::Standing me{.car = 1, .player = true, .lap = race.lap, .gap = 1.0};
        me.s = made.in.within(0.0, kLength);
        me.out = finished && mine <= 1;
        me.disqualified = finished && mine == 1;
        me.finished = finished && mine > 1;
        RaceState::Standing other{.car = 0, .player = false, .lap = leaderLap};
        other.s = made.in.within(0.0, kLength);
        race.order = {other, me};
        race.position = 2;
        race.yellow = flag == 1 ? Yellow::Single : flag == 2 ? Yellow::Double : Yellow::None;
        if (flag == 3 || flag == 4)
            race.safetyCar = SafetyCar::Shown{.ending = flag == 4};
        if (flag == 5)
            race.blue = BlueFlags::Shown{};
        if (racing && race.phase == RaceState::Phase::Lights) {
            // The start lights have its place
            addText(print, "none");
            continue;
        }
        const SessionStrip strip =
            sessionStrip(racing ? &race : nullptr, seconds, "Lap " + std::to_string(race.lap));
        std::vector<std::string> words{strip.clock, racing ? "Race" : "Practice"};
        if (!strip.flag.empty())
            words.push_back(strip.flag);
        words.push_back(strip.lap);
        words.push_back(racing ? colour(strip.tone) : "none");
        words.push_back(colour(strip.tone));
        words.emplace_back(strip.chequered ? "chequered" : "");
        words.emplace_back(strip.lastLap ? "last" : "");
        addText(print, joined(words));
    }
    CHECK(print.matches(kReferences[0]));
}

TEST_CASE("the cars near on the road are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const int n = 1 + made.pick(9.0);
        const int meAt = made.pick(n);
        RaceState race;
        race.phase = made.chance(0.1) ? RaceState::Phase::Lights : RaceState::Phase::Racing;
        race.laps = 5;
        for (int k = 0; k < n; k++) {
            RaceState::Standing it;
            it.car = static_cast<std::size_t>(k);
            it.player = k == meAt;
            it.lap = 1 + made.pick(3.0);
            it.gap = made.in.within(0.0, 90.0);
            it.s = made.in.within(0.0, kLength);
            it.distance = made.in.within(0.0, 3000.0);
            it.out = k != meAt && made.chance(0.1);
            it.finished = k != meAt && made.chance(0.05);
            race.order.push_back(it);
        }
        const auto split = [&](int k) -> std::optional<Split> {
            if (k < 0 || k >= n || !made.chance(0.8))
                return std::nullopt;
            Split out;
            out.car = static_cast<std::size_t>(k);
            out.gap = made.in.within(0.0, 12.0);
            if (!made.chance(0.2))
                out.grew = made.chance(0.3) ? made.in.within(-0.06, 0.06) : made.in.within(-2.0, 2.0);
            return out;
        };
        race.splits.ahead = split(meAt - 1);
        race.splits.behind = split(meAt + 1);
        const std::optional<double> best =
            made.chance(0.3) ? std::nullopt : std::optional(made.in.within(20000.0, 200000.0));
        std::vector<std::string> rows;
        for (const RoadRow& row : roadRows(race, kLength, best)) {
            std::vector<std::string> words{std::to_string(row.position), "D" + std::to_string(row.car)};
            if (!row.gap.empty())
                words.push_back(row.gap);
            if (!row.laps.empty())
                words.push_back(row.laps);
            if (!row.change.empty())
                words.push_back(row.change);
            words.emplace_back(row.trend > 0 ? "gain" : row.trend < 0 ? "loss" : "slate");
            rows.push_back(joined(words));
        }
        addText(print, joined(rows, "/"));
    }
    CHECK(print.matches(kReferences[1]));
}

TEST_CASE("the tyres and brakes are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const double low = std::round(made.in.within(60.0, 90.0));
        const double high = low + std::round(made.in.within(5.0, 40.0));
        std::array<TyreReading, kWheels> tyres;
        std::array<bool, kWheels> flat{};
        for (TyreReading& tyre : tyres) {
            if (made.chance(0.2))
                tyre.temp =
                    std::array{low - 25.0, low, high, high + 10.0, high + 15.0, 0.0}[static_cast<std::size_t>(
                        made.pick(6.0))];
            else
                tyre.temp = std::round(made.in.within(0.0, 180.0));
        }
        for (TyreReading& tyre : tyres)
            tyre.psi = made.in.within(15.0, 40.0);
        for (TyreReading& tyre : tyres) {
            if (made.chance(0.2))
                tyre.brake =
                    std::array{200.0, 450.0, 850.0, 1000.0}[static_cast<std::size_t>(made.pick(4.0))];
            else
                tyre.brake = std::round(made.in.within(0.0, 1200.0));
        }
        for (bool& one : flat)
            one = made.chance(0.2);
        std::vector<std::string> words;
        std::vector<std::string> looks;
        std::vector<std::string> inks;
        for (const TyreBlock& block :
             tyreBlocks(tyres, {low, high}, flat, TemperatureUnit::Celsius, PressureUnit::Bar)) {
            words.push_back(block.pressure);
            words.emplace_back("bar");
            if (!block.flat)
                words.push_back(block.temperature);
            words.push_back(block.brakeTemperature);
            looks.push_back(block.flat ? "var(--color-lc-loss)" : cssText(block.fill));
            looks.push_back(cssText(block.brake));
            inks.emplace_back(block.lightInk ? "light" : "dark");
        }
        words.emplace_back("Soft");
        words.emplace_back("100%");
        words.insert(words.end(), looks.begin(), looks.end());
        words.insert(words.end(), inks.begin(), inks.end());
        addText(print, joined(words));
    }
    CHECK(print.matches(kReferences[2]));
}

TEST_CASE("the rev lights and the dial are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const double start = made.in.around(3000.0, 8000.0);
        const double full = made.chance(0.05) ? start : start + made.in.within(100.0, 2000.0);
        const double rpm = made.chance(0.5) ? std::floor(made.in.within(0.0, 9000.0) + 0.5)
                                            : std::floor(made.in.around(start - 1000.0, full + 500.0) + 0.5);
        std::vector<std::string> words;
        for (const std::optional<Tone>& light : revStrip(rpm, {start, full}, 12))
            words.push_back(light ? colour(*light) : "off");
        words.push_back(js::toFixed(revDial(rpm, full) * 100.0, 1));
        words.push_back(spacedRevs(rpm));
        addText(print, joined(words));
    }
    CHECK(print.matches(kReferences[3]));
}
