// The tables of the HUD's fuller layouts against what the web version's Racing line, Endurance and Pit wall
// show of the same made-up cars and races (tests/field_rows_reference.inc, from tools/tables-reference.ts)
#include "core/js_text.hpp"
#include "fingerprint.hpp"
#include "hud/field_rows.hpp"
#include "hud/run_book.hpp"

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

#include "field_rows_reference.inc"

constexpr double kLength = 1000.0;

class Made {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    std::size_t pick(double n) { return static_cast<std::size_t>(in.within(0.0, n)); }
    double whole(double low, double high) { return std::floor(in.within(low, high) + 0.5); }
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

/// As the tool's `raceOf`, in its order
RaceState raceOf(Made& made) {
    using Phase = RaceState::Phase;
    RaceState race;
    const std::size_t n = 1 + made.pick(12.0);
    const std::size_t meAt = made.pick(static_cast<double>(n));
    race.phase = std::array{Phase::Lights, Phase::Racing, Phase::Racing, Phase::Racing,
                            Phase::Finished}[made.pick(5.0)];
    race.lap = 1 + static_cast<int>(made.pick(5.0));
    race.laps = 1 + static_cast<int>(made.pick(6.0));
    race.position = meAt + 1;
    const std::size_t flag = made.pick(7.0);
    double gap = 0.0;
    for (std::size_t i = 0; i < n; i++) {
        RaceState::Standing it;
        it.car = i;
        it.player = i == meAt;
        const double interval = i == 0 ? 0.0 : made.in.within(0.0, 40.0);
        gap += interval;
        if (!made.chance(0.3))
            it.best = made.whole(60000.0, 60020.0);
        it.lap = 1 + static_cast<int>(made.pick(5.0));
        it.gap = gap;
        it.interval = interval;
        if (it.best)
            it.last = made.chance(0.5) ? *it.best : *it.best + made.whole(0.0, 5000.0);
        it.penalty = made.chance(0.2) ? 5.0 : 0.0;
        it.s = made.in.within(0.0, kLength);
        it.distance = made.in.within(0.0, 3000.0);
        it.tyres = static_cast<CompoundSlot>(made.pick(5.0));
        if (made.chance(0.1)) {
            it.out = true;
            it.disqualified = made.chance(0.5);
        } else {
            it.finished = made.chance(0.1);
        }
        race.order.push_back(it);
    }
    const auto split = [&](std::size_t i) -> std::optional<Split> {
        if (i >= n || !made.chance(0.8))
            return std::nullopt;
        Split out{.car = i, .gap = made.in.within(0.0, 12.0)};
        if (!made.chance(0.2))
            out.grew = made.chance(0.3) ? made.in.within(-0.06, 0.06) : made.in.within(-2.0, 2.0);
        return out;
    };
    race.splits.ahead = split(meAt - 1);
    race.splits.behind = split(meAt + 1);
    race.yellow = flag == 1 ? Yellow::Single : flag == 2 ? Yellow::Double : Yellow::None;
    if (flag == 3 || flag == 4)
        race.safetyCar = SafetyCar::Shown{.ending = flag == 4};
    if (flag == 5)
        race.blue = BlueFlags::Shown{};
    return race;
}

std::size_t playerIn(const RaceState& race) {
    return race.position - 1;
}

std::string seconds(double penalty, const char* unit) {
    return "+" + js::text(penalty) + unit;
}

void add(std::vector<std::string>& words, const std::string& word) {
    if (!word.empty())
        words.push_back(word);
}

std::string moved(int trend, bool known) {
    return !known ? "" : trend > 0 ? "gain" : trend < 0 ? "loss" : "slate";
}

} // namespace

TEST_CASE("the order's table is the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const RaceState race = raceOf(made);
        const bool toLeader = made.chance(0.5);
        const bool grid = race.phase == RaceState::Phase::Lights;
        const std::vector<FieldRow> rows = fieldRows(race);
        std::vector<std::string> lines;
        int before = 0;
        for (const std::size_t at : leadersAndPlayer(rows.size(), playerIn(race), 10)) {
            const FieldRow& row = rows[at];
            std::vector<std::string> words{std::to_string(row.position), "D" + std::to_string(row.car)};
            if (row.penalty > 0.0)
                words.push_back(seconds(row.penalty, " s"));
            if (row.out)
                words.emplace_back(row.disqualified ? "DSQ" : "Out");
            else if (!grid)
                words.push_back(at == 0 ? (toLeader ? "Leader" : "Interval")
                                        : "+" + (toLeader ? row.toLeader : row.interval));
            if (row.last != formatLapTime({}))
                words.push_back(row.last);
            // Nobody holds it before the start there
            words.emplace_back(row.fastest && !grid ? "fastest" : "");
            words.emplace_back(row.fastestNow && !grid && !row.player ? "now" : "");
            words.emplace_back(before > 0 && row.position != before + 1 ? "jump" : "");
            before = row.position;
            lines.push_back(joined(words));
        }
        addText(print, joined(lines, "/"));
    }
    CHECK(print.matches(kReferences[0]));
}

TEST_CASE("the five round the player and the flag are the web version's") {
    constexpr std::array kColours{"chalk", "green", "amber", "azure", "chalk", "chalk", "loss"};
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const RaceState race = raceOf(made);
        const RaceFlag flag = raceFlag(race);
        std::vector<std::string> lines{kColours[static_cast<std::size_t>(flag.kind)], flag.word};
        const std::vector<FieldRow> rows = fieldRows(race);
        const std::size_t first = roundThePlayer(rows.size(), playerIn(race), 5);
        for (std::size_t at = first; at < std::min(rows.size(), first + 5); at++) {
            const FieldRow& row = rows[at];
            std::vector<std::string> words{std::to_string(row.position), "D" + std::to_string(row.car)};
            if (row.penalty > 0.0)
                words.push_back(seconds(row.penalty, "s"));
            if (row.out)
                words.emplace_back("Out");
            else if (!row.finished && !row.gap.empty())
                words.push_back((row.ahead ? "+" : "−") + row.gap);
            add(words, row.change);
            words.push_back(moved(row.trend, !row.change.empty()));
            lines.push_back(joined(words));
        }
        addText(print, joined(lines, "/"));
    }
    CHECK(print.matches(kReferences[1]));
}

TEST_CASE("the cars near on the road, the player in the middle, are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const RaceState race = raceOf(made);
        const std::optional<double> best =
            made.chance(0.3) ? std::nullopt : std::optional(made.in.within(20000.0, 200000.0));
        const bool racing = race.phase == RaceState::Phase::Racing;
        const std::vector<FieldRow> rows = fieldRows(race);
        std::vector<std::string> lines;
        for (const RoadRow& near : roadWindow(race, kLength, best, 7)) {
            const FieldRow& row = rows[static_cast<std::size_t>(near.position) - 1];
            CHECK(row.car == near.car);
            std::vector<std::string> words{std::to_string(near.position), "D" + std::to_string(near.car)};
            if (!near.laps.empty())
                words.push_back(near.laps.substr(0, near.laps.size() - 1) + " L");
            if (row.penalty > 0.0)
                words.push_back(seconds(row.penalty, " s"));
            if (racing) {
                add(words, near.gap);
                add(words, row.change);
            }
            words.push_back(moved(row.trend, racing && !row.change.empty()));
            lines.push_back(joined(words));
        }
        addText(print, joined(lines, "/"));
    }
    CHECK(print.matches(kReferences[2]));
}

TEST_CASE("the gaps along the road are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const RaceState race = raceOf(made);
        const std::optional<double> best =
            made.chance(0.3) ? std::nullopt : std::optional(made.in.within(20000.0, 200000.0));
        std::vector<std::string> lines;
        for (const RoadRow& near : roadRows(race, kLength, best, 2)) {
            std::vector<std::string> words{std::to_string(near.position), "D" + std::to_string(near.car)};
            if (!near.laps.empty())
                words.push_back(near.laps.substr(0, near.laps.size() - 1) + " L");
            add(words, near.road);
            lines.push_back(joined(words));
        }
        addText(print, joined(lines, "/"));
    }
    CHECK(print.matches(kReferences[3]));
}

TEST_CASE("the fuel's page is the web version's") {
    using Phase = RaceState::Phase;
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        RaceState race;
        race.phase = std::array{Phase::Lights, Phase::Racing, Phase::Racing, Phase::Finished}[made.pick(4.0)];
        const bool racing = made.chance(0.6);
        if (racing) {
            race.lap = 1 + static_cast<int>(made.pick(5.0));
            if (!made.chance(0.2))
                race.laps = 1 + static_cast<int>(made.pick(8.0));
        }
        const double fuel = made.in.within(0.02, 60.0);
        const double start = made.chance(0.1) ? 0.0 : fuel + made.in.within(0.0, 20.0);
        const std::optional<double> perLap =
            made.chance(0.2) ? std::nullopt : std::optional(made.in.within(0.5, 9.0));
        const FuelSheet sheet =
            fuelSheet(fuel, perLap, start, racing ? &race : nullptr, made.in.within(0.0, 1.0));
        const auto places = [](const std::optional<double>& value, int digits) {
            return value ? js::toFixed(*value, digits) : std::string("--");
        };
        const auto margin = [](double value) {
            return (value < 0.0 ? "−" : "+") + js::toFixed(std::abs(value), 1);
        };
        std::vector<std::string> words{"On board",     places(sheet.fuel, 1),   "kg",
                                       "Laps of fuel", places(sheet.laps, 1),   "laps",
                                       "Per lap",      places(sheet.perLap, 2), "kg"};
        if (sheet.toGo) {
            words.insert(words.end(), {"Laps to go", places(sheet.toGo, 1), "At flag"});
            const std::optional<double> kg = sheet.marginKg();
            words.push_back(kg ? margin(*kg) : "--");
            words.emplace_back("kg");
            if (kg)
                words.emplace_back(*kg < 0.0 ? "Short" : "Spare");
        } else {
            words.insert(words.end(), {"Used", places(sheet.used, 1), "kg"});
        }
        words.emplace_back(sheet.low ? "low" : "");
        words.push_back(js::text(sheet.share));
        const std::optional<double> laps = sheet.marginLaps();
        words.emplace_back(!laps ? "" : *laps >= 0.0 ? "gain" : "loss");
        words.push_back(laps ? margin(*laps) : "");
        addText(print, joined(words));
    }
    CHECK(print.matches(kReferences[4]));
}

TEST_CASE("the tyres' page and the car's condition are the web version's") {
    constexpr std::array kLevels{"cold", "ideal", "caution", "hot"};
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const double low = made.whole(60.0, 90.0);
        const double high = low + made.whole(5.0, 40.0);
        std::array<TyreReading, kWheels> tyres;
        const auto warm = [&] {
            return made.chance(0.2)
                       ? std::array{low, low - 1.0, high, high + 1.0, high + 10.0}[made.pick(5.0)]
                       : made.whole(0.0, 180.0);
        };
        const auto four = [&](auto&& make, auto&& put) {
            for (std::size_t k = 0; k < kWheels; k++)
                put(k, make());
        };
        four(warm, [&](std::size_t k, double v) { tyres[k].temp = v; });
        for (TyreReading& tyre : tyres)
            for (double& band : tyre.bands)
                band = warm();
        const auto pounds = [&] { return made.in.within(15.0, 40.0); };
        four(pounds, [&](std::size_t k, double v) { tyres[k].psi = v; });
        four(pounds, [&](std::size_t k, double v) { tyres[k].bestPsi = v; });
        if (made.chance(0.5))
            for (TyreReading& tyre : tyres)
                tyre.bestPsi = tyre.psi - (tyre.bestPsi - 27.0) / 20.0;
        four([&] { return made.whole(0.0, 1200.0); }, [&](std::size_t k, double v) { tyres[k].brake = v; });
        four([&] { return made.in.within(0.0, 110.0); },
             [&](std::size_t k, double v) { tyres[k].wearPct = v; });
        for (double TyreReading::* wrong :
             {&TyreReading::graining, &TyreReading::blistering, &TyreReading::flatSpot, &TyreReading::dirt})
            four([&] { return made.chance(0.6)   ? 0.0
                              : made.chance(0.1) ? 0.12
                                                 : made.in.within(0.0, 1.0); },
                 [&](std::size_t k, double v) { tyres[k].*wrong = v; });
        std::optional<DamageReading> damage = DamageReading{};
        four([&] { return made.chance(0.1); }, [&](std::size_t k, bool v) { damage->punctured[k] = v; });
        const auto level = [&] {
            return made.chance(0.5)   ? 0.0
                   : made.chance(0.2) ? std::array{0.1, 0.4}[made.pick(2.0)]
                                      : made.in.within(0.0, 1.0);
        };
        for (double DamageReading::* zone :
             {&DamageReading::front, &DamageReading::rear, &DamageReading::left, &DamageReading::right})
            (*damage).*zone = level();
        four(level, [&](std::size_t k, double v) { damage->suspension[k] = v; });
        damage->out = made.chance(0.05);
        if (made.chance(0.1))
            damage.reset();

        std::vector<std::string> words;
        std::vector<std::string> heats;
        std::vector<std::string> strips;
        std::vector<std::string> offsets;
        for (const TyreSheet& tyre :
             tyreSheets(tyres, {low, high}, damage ? damage->punctured : std::array<bool, kWheels>{},
                        TemperatureUnit::Celsius, PressureUnit::Bar)) {
            if (tyre.flat)
                words.emplace_back("Flat");
            else
                words.insert(words.end(), {js::text(tyre.life), "%"});
            words.push_back(tyre.temperature);
            add(words, tyre.outside > 0.0 ? "Hot" : tyre.outside < 0.0 ? "Cold" : tyre.condition);
            words.insert(words.end(), {tyre.pressure, "bar", tyre.brake, "Brk"});
            for (const TyreSheet::Strip& strip : tyre.strips) {
                heats.push_back(cssText(strip.heat));
                strips.push_back(kLevels[static_cast<std::size_t>(strip.level)] + strip.temperature);
            }
            offsets.push_back((tyre.offsetGood ? "gain" : "caution") + tyre.offset);
        }
        words.insert(words.end(), heats.begin(), heats.end());
        const ConditionLine line = conditionLine(damage);
        words.emplace_back(line.tone == Tone::Loss      ? "loss"
                           : line.tone == Tone::Caution ? "caution"
                                                        : "slate");
        words.push_back(line.words);
        words.insert(words.end(), strips.begin(), strips.end());
        words.insert(words.end(), offsets.begin(), offsets.end());
        addText(print, joined(words));
    }
    CHECK(print.matches(kReferences[5]));
}

TEST_CASE("the sectors against the bests are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        BladeInputs in;
        std::array<std::optional<double>, 3> bests;
        for (std::optional<double>& best : bests)
            if (!made.chance(0.3))
                best = made.in.within(20000.0, 40000.0);
        for (std::size_t k = 0; k < 3; k++) {
            if (made.chance(0.1))
                in.sectorTimesMs[k] = 0.0;
            else if (made.chance(0.3) && bests[k])
                in.sectorTimesMs[k] = *bests[k] + made.in.within(-1.0, 1.0);
            else
                in.sectorTimesMs[k] = made.in.within(20000.0, 40000.0);
        }
        if (made.chance(0.5))
            in.race = BladeInputs::Race{};
        in.currentSector = 1 + static_cast<int>(made.pick(3.0));
        in.outLap = made.chance(0.1);
        in.currentLapTimeMs = made.in.within(0.0, 90000.0);
        std::vector<std::string> lines;
        const auto reads = sectorReads(in, bests);
        for (std::size_t k = 0; k < 3; k++) {
            const SectorRead& read = reads[k];
            std::vector<std::string> words{"S" + std::to_string(k + 1)};
            const bool best = read.mark == Tone::Best;
            const bool own = read.mark == Tone::Gain;
            if (best || own)
                words.emplace_back(best ? "Best" : "PB");
            words.push_back(read.time);
            add(words, read.state == SectorRead::State::Running ? "live" : read.delta);
            words.emplace_back(!read.mark ? "" : best ? "best" : own ? "gain" : "caution");
            lines.push_back(joined(words));
        }
        addText(print, joined(lines, "/"));
    }
    CHECK(print.matches(kReferences[6]));
}

TEST_CASE("a finished lap's sectors are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const double ms = made.in.within(40000.0, 120000.0);
        RunBook::Frame f{.lap = 1};
        for (double& sector : f.sectors)
            sector = made.chance(0.2) ? 0.0 : made.in.within(20000.0, 40000.0);
        RunBook book;
        book.update(f);
        f.lap = 2;
        f.last = ms;
        // By then the first of the next lap may have begun
        f.sectors = {1.0, 1.0, 1.0};
        book.update(f);
        REQUIRE(book.laps().size() == 1);
        print.add(book.laps()[0].ms);
        for (const std::optional<double>& sector : book.laps()[0].sectors)
            print.add(sector.value_or(-1.0));
    }
    CHECK(print.matches(kReferences[7]));
}

TEST_CASE("a run's book") {
    RunBook book;
    RunBook::Frame f{.runId = 1,
                     .lap = 3,
                     .last = 70000.0,
                     .bestSectors = {{20000.0, {}, {}}},
                     .fuel = 20.0,
                     .speed = 50.0};
    book.update(f);
    CHECK(book.laps().empty());
    CHECK(book.startFuel() == 20.0);
    CHECK(book.topSpeed() == 50.0);
    CHECK(book.startBests()[0] == 20000.0);

    // A new best waits for the next lap; the fuel is the most that was on board
    f.bestSectors[0] = 19000.0;
    f.fuel = 18.0;
    f.speed = 210.0;
    book.update(f);
    CHECK(book.startBests()[0] == 20000.0);
    CHECK(book.startFuel() == 20.0);
    f.lap = 4;
    f.last = 69000.0;
    f.lastCounts = false;
    f.speed = 180.0;
    book.update(f);
    CHECK(book.startBests()[0] == 19000.0);
    CHECK(book.topSpeed() == 210.0);
    REQUIRE(book.laps().size() == 1);
    CHECK(book.laps()[0] == DrivenLap{.lap = 1, .ms = 69000.0, .valid = false});
    f.fuel = 45.0;
    book.update(f);
    CHECK(book.startFuel() == 45.0);
    CHECK(book.laps().size() == 1);

    // The newest first, and only so many
    for (int i = 0; i < 20; i++) {
        f.lap++;
        book.update(f);
    }
    REQUIRE(book.laps().size() == RunBook::kLaps);
    CHECK(book.laps().front().lap == 21);
    CHECK(book.laps().back().lap == 10);

    // Another run
    f.runId = 2;
    f.fuel = 10.0;
    f.speed = 0.0;
    book.update(f);
    CHECK(book.laps().empty());
    CHECK(book.startFuel() == 10.0);
    CHECK(book.topSpeed() == 0.0);
}
