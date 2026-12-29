// What the layouts after other projects' HUDs work out for themselves against the web version's own
// functions, for the same made-up cars and races (tests/third_party_reference.inc, from
// tools/third-party-reference.ts)
#include "fingerprint.hpp"
#include "hud/race_screens.hpp"
#include "hud/third_party.hpp"
#include "hud/tiny_pedal.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace lcd;
using namespace lcd::hud;

namespace {

#include "third_party_reference.inc"

constexpr double kLength = 1000.0;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

class Made {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    std::size_t pick(double n) { return static_cast<std::size_t>(in.within(0.0, n)); }
    int number(double n) { return static_cast<int>(pick(n)); }
    double within(double low, double high) { return in.within(low, high); }
    /// None in so many cases
    std::optional<double> maybe(double share, const std::function<double()>& value) {
        return chance(share) ? std::nullopt : std::optional(value());
    }
    Inputs in;
};

void addText(Fingerprint& print, const std::string& text) {
    if (std::getenv("LCD_LINES") != nullptr)
        std::cerr << text << '\n';
    print.add(static_cast<double>(text.size()));
    for (const char c : text)
        print.add(static_cast<unsigned char>(c));
}

void check(const char* name, const std::function<void(Made&, Fingerprint&)>& once) {
    const auto* reference =
        std::ranges::find_if(kReferences, [name](const Reference& r) { return std::string(r.name) == name; });
    REQUIRE(reference != std::end(kReferences));
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++)
        once(made, print);
    CHECK(print.matches(*reference));
}

std::vector<RaceState::Standing> field(Made& made) {
    const std::size_t n = 1 + made.pick(14.0);
    const std::size_t me = made.pick(static_cast<double>(n));
    std::vector<RaceState::Standing> out;
    for (std::size_t i = 0; i < n; i++) {
        RaceState::Standing it{.car = i, .player = i == me};
        it.s = made.within(0.0, kLength);
        it.distance = made.within(0.0, 4000.0);
        it.gap = made.within(0.0, 300.0);
        it.interval = made.maybe(0.1, [&] { return made.within(0.0, 120.0); });
        it.inPits = made.chance(0.1);
        it.out = made.chance(0.1);
        it.finished = made.chance(0.05);
        it.best = made.maybe(0.2, [&] { return 60000.0 + made.number(4.0); });
        it.last = made.maybe(0.2, [&] { return 60000.0 + made.number(4.0); });
        out.push_back(it);
    }
    return out;
}

} // namespace

TEST_CASE("TinyPedal's colours are the web version's") {
    check("cells", [](Made& made, Fingerprint& print) {
        const double low = made.within(60.0, 90.0);
        const double temperature = made.chance(0.02) ? kNaN : made.within(-120.0, 220.0);
        const tiny::Cell tyre = tiny::tyreCell(temperature, std::array{low, low + made.within(5.0, 30.0)});
        const tiny::Cell brake = tiny::brakeCell(made.chance(0.02) ? kNaN : made.within(-120.0, 1000.0));
        for (const tiny::Cell& cell : {tyre, brake}) {
            print.add(cell.fill);
            print.add(cell.ink);
        }
        const double severity = made.within(0.0, 1.0);
        print.add(tiny::damageColour(severity, made.chance(0.05)));
        print.add(tiny::pressureColour(made.chance(0.05) ? kNaN : made.within(-1.5, 1.5)));
    });
}

TEST_CASE("TinyPedal's rev counter, delta and fuel are the web version's") {
    check("revs", [](Made& made, Fingerprint& print) {
        const double high = made.chance(0.03) ? 0.0 : made.within(4000.0, 12000.0);
        const double low = made.chance(0.05) ? high + 50.0 : high * made.within(0.6, 0.95);
        const tiny::Revs got = tiny::revs(made.within(0.0, 1.1) * high, std::array{low, high});
        const std::optional<double> delta =
            made.maybe(0.1, [&] { return made.chance(0.05) ? 0.0 : made.within(-3.0, 3.0); });
        const tiny::DeltaBar bar =
            made.chance(0.5) ? tiny::deltaBar(delta) : tiny::deltaBar(delta, made.within(0.0, 3.0));
        print.add(got.share);
        print.add(static_cast<int>(got.zone));
        print.add(bar.known);
        print.add(bar.gain);
        print.add(bar.from);
        print.add(bar.width);
    });
    check("fuel", [](Made& made, Fingerprint& print) {
        const double kg = made.chance(0.1) ? made.within(0.0, 1.6) : made.within(-0.5, 60.0);
        const auto perLap = made.maybe(0.2, [&] { return made.chance(0.1) ? 0.005 : made.within(0.5, 4.0); });
        const double start = made.chance(0.1) ? 0.0 : made.within(0.0, 70.0);
        const auto best = made.maybe(0.4, [&] { return made.within(50000.0, 120000.0); });
        const auto last = made.maybe(0.4, [&] { return made.within(50000.0, 120000.0); });
        std::optional<RaceState> race;
        if (!made.chance(0.3)) {
            race.emplace();
            if (!made.chance(0.2))
                race->laps = 1 + made.number(30.0);
            race->lap = 1 + made.number(30.0);
        }
        const tiny::Fuel f = tiny::fuel(kg, perLap, start, best ? best : last, race ? &*race : nullptr,
                                        made.within(-0.1, 1.1));
        std::array<double, 4> ratios{};
        for (double& ratio : ratios)
            ratio = made.chance(0.02) ? kNaN : made.within(-0.8, 0.8);
        const double brake = made.within(0.0, 0.3);
        const double throttle = made.within(0.0, 0.3);
        const tiny::Slips slips = tiny::slips(ratios, throttle, brake, made.within(0.0, 60.0));
        std::array<double, 4> loads{};
        for (double& load : loads)
            load = made.chance(0.1) ? kNaN : made.within(-200.0, 4000.0);
        for (const double value : {f.left, f.laps.value_or(-1.0), f.minutes.value_or(-1.0),
                                   f.atEnd.value_or(-999.0), f.missing.value_or(-1.0), f.share, f.startShare})
            print.add(value);
        print.add(f.low);
        print.add(slips.lock);
        print.add(slips.spin);
        for (const double share : tiny::loadShares(loads))
            print.add(share);
    });
}

TEST_CASE("TinyPedal's flags are the web version's") {
    check("flags", [](Made& made, Fingerprint& print) {
        constexpr std::array kPhases{PitPhase::Track, PitPhase::Approach,  PitPhase::Lane,
                                     PitPhase::Box,   PitPhase::Servicing, PitPhase::Released};
        const double speed = made.within(0.0, 120.0);
        std::optional<PitReading> pit;
        if (!made.chance(0.2)) {
            pit.emplace();
            pit->phase = kPhases[made.pick(6.0)];
            pit->overLimit = made.chance(0.3);
            pit->limiter = made.chance(0.5);
            pit->left = made.chance(0.3) ? 0.0 : made.within(0.0, 9.0);
        }
        std::optional<RaceState> race;
        if (!made.chance(0.2)) {
            race.emplace();
            race->yellow = std::array{Yellow::None, Yellow::Single, Yellow::Double}[made.pick(3.0)];
            if (made.chance(0.3))
                race->safetyCar.emplace();
            if (made.chance(0.3))
                race->blue = BlueFlags::Shown{};
            race->order.push_back({.player = true, .finished = made.chance(0.2)});
        }
        const auto got = tiny::flags(pit ? &*pit : nullptr, race ? &*race : nullptr, speed, made.chance(0.3));
        const tiny::Compound tag = tiny::compound(static_cast<CompoundSlot>(made.pick(5.0)));
        print.add(static_cast<double>(got.size()));
        for (const tiny::Flag& flag : got) {
            print.add(flag.fill);
            addText(print, flag.word);
        }
        addText(print, std::string(1, tag.letter));
        print.add(tag.colour);
    });
    PitReading pit;
    pit.orders = {.compound = CompoundSlot::Wet, .repair = true, .boxing = false};
    pit.repair = 4.25;
    CHECK(tiny::pitEstimate(pit) == tiny::PitEstimate{"Rdy", false, "4.3s", {'W', 0x44aaff}});
    pit.orders.boxing = true;
    pit.orders.repair = false;
    CHECK(tiny::pitEstimate(pit) == tiny::PitEstimate{"Box", true, "0.0s", {'W', 0x44aaff}});
    pit.phase = PitPhase::Lane;
    pit.toBox = 41.6;
    CHECK(tiny::pitEstimate(pit).box == "42m");
    pit.toBox = -3.0;
    CHECK(tiny::pitEstimate(pit).box == "0m");
    pit.phase = PitPhase::Servicing;
    pit.total = 6.0;
    pit.left = 2.25;
    CHECK(tiny::pitEstimate(pit) == tiny::PitEstimate{"2.3s", true, "6.0s", {'W', 0x44aaff}});
}

TEST_CASE("the third-party lists are the web version's") {
    check("lists", [](Made& made, Fingerprint& print) {
        RaceState race;
        race.order = field(made);
        const auto best = made.maybe(0.3, [&] { return 60000.0 + made.number(4.0); });
        const auto last = made.maybe(0.3, [&] { return 60000.0 + made.number(4.0); });
        const auto fastest = bestOfAll(&race, best);
        const GapsTo gaps = made.chance(0.5) ? GapsTo::Leader : GapsTo::Player;
        const std::size_t rows = 4 + made.pick(8.0);
        print.add(fastest.value_or(-1.0));
        const auto marks = [&print](const ListRow& row) {
            print.add(row.fastest);
            print.add(row.fastestNow);
            print.add(row.ownBest);
        };
        for (const ListRow& row : orderRows(race, gaps, kLength, fastest, rows)) {
            print.add(static_cast<double>(row.car));
            print.add(row.position);
            print.add(row.gap.value_or(-1.0));
            print.add(row.laps);
            marks(row);
        }
        print.add(-2.0);
        for (const ListRow& row : nearRows(race, kLength, best ? best : last, fastest, 1 + made.pick(4.0))) {
            print.add(static_cast<double>(row.car));
            print.add(*row.gap);
            print.add(row.laps + 0.0);
            marks(row);
        }
    });
    RaceState nobody;
    nobody.order.push_back({.car = 0});
    CHECK(nearRows(nobody, kLength, {}, {}, 3).empty());
    CHECK(pitWord({}).empty());
    CHECK(pitWord({.inPits = true}) == "PIT");
    CHECK(pitWord({.inPits = true, .inBox = 2.44}) == "PIT 2.4");
    CHECK(pitWord({.out = true, .inPits = true}).empty());
    CHECK(pitWord({.finished = true, .inPits = true, .inBox = 1.0}).empty());
}

TEST_CASE("Head to Head's neighbours are the web version's") {
    check("neighbours", [](Made& made, Fingerprint& print) {
        RaceState race;
        race.order = field(made);
        const auto best = made.maybe(0.3, [&] { return made.within(50000.0, 120000.0); });
        const auto last = made.maybe(0.3, [&] { return made.within(500.0, 120000.0); });
        const auto me = static_cast<std::size_t>(
            std::ranges::find(race.order, true, &RaceState::Standing::player) - race.order.begin());
        race.position = me + 1;
        const auto split = [&](std::size_t at) -> std::optional<Split> {
            if (made.chance(0.5))
                return {};
            const std::size_t car = made.chance(0.8) ? at : 99;
            return Split{.car = car, .gap = made.within(0.0, 90.0)};
        };
        race.splits.ahead = split(me - 1);
        race.splits.behind = split(me + 1);
        const HeadToHead got = headToHead(race, best, last);
        print.add(got.position);
        addText(print, got.best);
        addText(print, got.last);
        for (const std::optional<Neighbour>& next : {got.ahead, got.behind}) {
            if (!next) {
                print.add(-1.0);
                continue;
            }
            CHECK(next->position == static_cast<int>(next->car) + 1);
            CHECK(next->slower == (next->delta == "N/A" ? 0 : next->delta[0] == '\xe2' ? -1 : 1));
            print.add(static_cast<double>(next->car));
            addText(print, next->best);
            addText(print, next->last);
            addText(print, next->gap);
            addText(print, next->delta);
        }
    });
    check("texts", [](Made& made, Fingerprint& print) {
        addText(print, wideLapTime(made.maybe(0.1, [&] { return made.within(-1000.0, 7000000.0); })));
        addText(print, shortDelta(made.maybe(
                           0.1, [&] { return made.chance(0.1) ? 0.0 : made.within(-90.0, 90.0); })));
        addText(print, longClock(made.within(-10.0, 20000.0)));
    });
    RaceState race;
    race.lap = 3;
    CHECK(!fuelAtFlag(20.0, 2.0, &race));
    race.laps = 10;
    CHECK(fuelAtFlag(20.0, 2.0, &race) == 4.0);
    CHECK(!fuelAtFlag(20.0, {}, &race));
    CHECK(!fuelAtFlag(20.0, 2.0, nullptr));
    race.lap = 12;
    CHECK(fuelAtFlag(20.0, 2.0, &race) == 20.0);
}

TEST_CASE("the bars for a car alongside are the web version's") {
    check("sides", [](Made& made, Fingerprint& print) {
        std::vector<RadarBlip> cars(made.pick(6.0));
        for (RadarBlip& car : cars) {
            car.x = made.within(-5.0, 5.0);
            car.z = made.within(-6.0, 6.0);
        }
        const BothSides got = alongside(cars);
        for (const std::optional<Alongside>& side : {got.left, got.right}) {
            print.add(side ? side->from : -1.0);
            if (side)
                print.add(side->to);
        }
    });
}

TEST_CASE("the pedals' trail holds what it needs, and no more") {
    PedalTrail trail;
    CHECK(trail.last(0.0, 3000.0).empty());
    const auto throttle = [](double value) { return PedalTrail::Sample{.throttle = value}; };
    trail.add(throttle(0.5), 1000.0);
    trail.add(throttle(0.5), 1016.0);
    trail.add(throttle(1.0), 1500.0);
    auto points = trail.last(2000.0, 3000.0);
    // The first, what held until the change, the change, and now
    REQUIRE(points.size() == 4);
    CHECK(points[1].at == 1484.0);
    CHECK(points[1].sample.throttle == 0.5);
    CHECK(points[2].at == 1500.0);
    CHECK(points[3].at == 2000.0);
    CHECK(points[3].sample.throttle == 1.0);
    // What was before the window is carried to its start
    points = trail.last(4600.0, 3000.0);
    REQUIRE(points.size() == 2);
    CHECK(points[0].at == 1600.0);
    CHECK(points[0].sample.throttle == 1.0);
    trail.add(throttle(0.0), 9000.0);
    CHECK(trail.last(9000.0, 100000.0).size() == 4);
    trail.clear();
    CHECK(trail.last(9000.0, 3000.0).empty());
}

TEST_CASE("a car in the pit lane says so, and for how long it has stood in its box") {
    RaceState race;
    race.order = {{.car = 0, .player = true}, {.car = 1}, {.car = 2, .inPits = true}};
    race.order[1].inPits = true;
    race.order[1].box = RaceState::Standing::Box{.done = 2.44, .total = 9.0};
    const std::vector<ListRow> rows = orderRows(race, GapsTo::Leader, kLength, std::nullopt, 5);
    REQUIRE(rows.size() == 3);
    CHECK(pitWord(rows[0]).empty());
    CHECK(pitWord(rows[1]) == "PIT 2.4");
    CHECK(pitWord(rows[2]) == "PIT");
    CHECK(pitWord(ListRow{.out = true, .inPits = true}).empty());
}

TEST_CASE("Blocks' colours, words and flag are the web version's") {
    check("blocks", [](Made& made, Fingerprint& print) {
        const auto time = [&] { return 60000.0 + made.number(5.0) / 2.0; };
        const double ms = time();
        const std::optional<double> delta =
            made.maybe(0.1, [&] { return made.chance(0.05) ? kNaN : made.within(-13.0, 13.0); });
        const auto best = made.maybe(0.2, time);
        const auto previous = made.maybe(0.3, time);
        const Tone tone = blocksSector(ms, best, previous, made.chance(0.5));
        print.add(tone == Tone::Best ? 0 : tone == Tone::Gain ? 1 : tone == Tone::Loss ? 2 : 3);
        print.add(blocksDelta(delta));
    });
    check("flagRow", [](Made& made, Fingerprint& print) {
        const bool final = made.chance(0.4);
        std::optional<RaceState> race;
        if (!made.chance(0.15)) {
            race = RaceState{};
            race->phase = RaceState::Phase::Racing;
            // The last lap, or not
            race->laps = 5;
            race->lap = final ? 5 : 2;
            if (made.chance(0.15)) {
                race->safetyCar = SafetyCar::Shown{};
                race->safetyCar->ending = made.chance(0.5);
                race->safetyCar->spare = made.within(-1.5, 1.5);
            }
            if (!made.chance(0.6))
                race->yellow = std::array{Yellow::Single, Yellow::Double}[made.pick(2.0)];
            if (made.chance(0.15))
                race->phase = RaceState::Phase::Finished;
            if (made.chance(0.3))
                race->blue = BlueFlags::Shown{.car = 7};
            const bool warned = made.chance(0.5);
            if (race->blue)
                race->blue->warned = warned;
            race->order.push_back({.player = true, .lap = race->lap});
            const bool disqualified = made.chance(0.2);
            const bool out = made.chance(0.2);
            // While it races, the car is in it
            const bool over = race->phase == RaceState::Phase::Finished;
            race->order[0].disqualified = over && disqualified;
            race->order[0].out = over && out;
        }
        LimitsReading limits;
        limits.quarters = made.chance(0.5);
        if (made.chance(0.1)) {
            limits.pending = LimitsReading::Pending{};
            limits.pending->stage = LimitsReading::Pending::Stage::GiveBack;
        }
        if (made.chance(0.15)) {
            LimitsCall call;
            call.kind = LimitsCall::Kind::LapDeleted;
            limits.call = std::make_shared<const LimitsCall>(call);
        }
        limits.of = made.chance(0.3) ? 0 : 3;
        limits.points = limits.quarters ? made.number(12.0) / 4.0 : made.number(3.0);
        const bool off = made.chance(0.3);
        const double lapTime = made.within(0.0, 12000.0);
        const auto got = blocksFlag(race ? &*race : nullptr, limits, off, made.chance(0.3), lapTime,
                                    [](std::size_t car) { return std::string(car == 7 ? "ABC" : "?"); });
        print.add(got ? static_cast<double>(got->kind) : -1.0);
        if (got)
            addText(print, got->text);
    });
    // Half a millisecond is no difference, nor is half a second too fast for the safety car
    CHECK(blocksSector(60000.49, 60000.0, {}, true) == Tone::Best);
    CHECK(blocksSector(60000.51, 60000.0, {}, true) == Tone::Caution);
    RaceState race;
    race.phase = RaceState::Phase::Racing;
    race.safetyCar = SafetyCar::Shown{};
    const auto kind = [&](double spare) {
        race.safetyCar->spare = spare;
        return blocksFlag(&race, {}, false, false, 0.0, {})->kind;
    };
    CHECK(kind(-0.49) == BlocksFlag::Kind::Yellow);
    CHECK(kind(-0.51) == BlocksFlag::Kind::Wrong);
}

TEST_CASE("the gaps in Blocks and Grand Prix are the web version's") {
    check("gapWords", [](Made& made, Fingerprint& print) {
        RaceState race;
        race.order = field(made);
        for (RaceState::Standing& it : race.order)
            it.lap = 1 + made.number(5.0);
        const GapsTo gaps = made.chance(0.5) ? GapsTo::Leader : GapsTo::Player;
        // As in the web, whose sum needs the gap of the car before
        for (const ListRow& row : orderRows(race, gaps, kLength, std::nullopt, race.order.size()))
            addText(print, blocksGap(row, gaps, race.order[0].lap));
        const auto me = std::ranges::find(race.order, true, &RaceState::Standing::player);
        const auto rows = grandPrixRows(race.order.size(), static_cast<std::size_t>(me - race.order.begin()));
        print.add(static_cast<double>(rows.size()));
        for (const std::size_t row : rows)
            print.add(static_cast<double>(row));
        addText(print, grandPrixGap(race, made.pick(static_cast<double>(race.order.size())), gaps));
    });
    check("tyres", [](Made& made, Fingerprint& print) {
        const GrandPrixTyres tyres = grandPrixTyres(static_cast<CompoundSlot>(made.pick(5.0)));
        print.add(grandPrixHeat(std::round(made.within(55.0, 120.0))));
        print.add(grandPrixWear(std::round(made.within(25.0, 75.0))));
        addText(print, std::string(1, tyres.letter));
        print.add(tyres.colour);
    });
    CHECK(grandPrixRows(9, {}) == std::vector<std::size_t>{0, 1, 2, 3, 4, 5});
    RaceState race;
    race.order = {{.car = 0, .best = 61000.0}, {.car = 1, .gap = 3.0, .inPits = true}};
    race.order[1].box = RaceState::Standing::Box{.done = 2.44, .total = 9.0};
    CHECK(grandPrixGap(race, 1, GapsTo::Leader) == "PIT 2.4");
    // On the road, a car ahead has the minus
    CHECK(retroGap({.gap = 1.42}) == "\u22121.4");
    CHECK(retroGap({.gap = -0.84}) == "+0.8");
    CHECK(retroGap({.gap = 0.0}) == "+0.0");
    CHECK(retroGap({.player = true, .gap = 5.0}) == "0.0");
    CHECK(retroGap({.gap = 1.0, .inPits = true}) == "PIT");
}
