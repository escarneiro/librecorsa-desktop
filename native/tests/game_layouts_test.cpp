// What the GT-Like, F1-Like and ACC-Like layouts work out for themselves against the web version's own
// functions, for the same made-up cars and races (tests/game_layouts_reference.inc, from
// tools/game-layouts-reference.ts)
#include "core/js_text.hpp"
#include "fingerprint.hpp"
#include "hud/acc_like.hpp"
#include "hud/gt_like.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace lcd;
using namespace lcd::hud;

namespace {

#include "game_layouts_reference.inc"

using Phase = RaceState::Phase;
constexpr double kLength = 1000.0;

class Made {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    std::size_t pick(double n) { return static_cast<std::size_t>(in.within(0.0, n)); }
    int number(double n) { return static_cast<int>(pick(n)); }
    double within(double low, double high) { return in.within(low, high); }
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

PitReading madePit(Made& made) {
    constexpr std::array kPhases{PitPhase::Track, PitPhase::Approach,  PitPhase::Lane,
                                 PitPhase::Box,   PitPhase::Servicing, PitPhase::Released};
    PitReading pit;
    pit.phase = kPhases[made.pick(6.0)];
    pit.total = made.chance(0.2) ? 0.0 : made.within(0.0, 20.0);
    pit.repair = made.within(-1.0, 12.0);
    pit.orders.repair = made.chance(0.5);
    return pit;
}

RaceCall madeCall(std::size_t which, std::uint64_t id) {
    using Said = RaceCall::Kind;
    using Flag = RaceCall::Flag;
    // The player's car is 0
    RaceCall call{.id = id, .car = 0, .other = 2};
    switch (which) {
    case 0:
        call.kind = Said::Investigation;
        break;
    case 1:
        call.kind = Said::Penalty;
        call.why = RaceFault::Collision;
        call.seconds = 5.0;
        break;
    case 2:
        call.kind = Said::Warning;
        call.why = RaceFault::BlueFlag;
        break;
    case 3:
        call.kind = Said::NoAction;
        break;
    case 4:
        call.kind = Said::Out;
        call.car = 2;
        call.why = RaceFault::Damage;
        break;
    case 5:
        call.kind = Said::Flag;
        call.flag = Flag::Yellow;
        break;
    case 6:
        call.kind = Said::Flag;
        call.flag = Flag::DoubleYellow;
        break;
    default:
        call.kind = Said::Green;
        break;
    }
    return call;
}

struct News {
    LimitsReading limits;
    std::uint64_t limitsId = 0;
    bool offTrack = false;
    std::optional<RaceState> race;
    std::optional<PitReading> pit;

    BannerNews told() const {
        return {.limits = limits,
                .limitsId = limitsId,
                .offTrack = offTrack,
                .race = race ? &*race : nullptr,
                .pit = pit ? &*pit : nullptr};
    }
};
News madeNews(Made& made, const std::function<std::uint64_t()>& id) {
    using Stage = LimitsReading::Pending::Stage;
    News news;
    if (const std::size_t stage = made.pick(5.0); stage >= 2) {
        LimitsReading::Pending pending;
        pending.stage = std::array{Stage::Off, Stage::Judging, Stage::GiveBack}[stage - 2];
        if (!made.chance(0.3))
            pending.gained = made.within(0.0, 3.0);
        if (!made.chance(0.5))
            pending.place = 1 + made.pick(9.0);
        pending.progress = made.within(0.0, 1.0);
        pending.left = made.within(0.0, 9.0);
        news.limits.pending = pending;
    }
    std::optional<LimitsCall::Kind> call;
    if (made.chance(0.4))
        call = static_cast<LimitsCall::Kind>(made.pick(7.0));
    news.limits.quarters = made.chance(0.3);
    news.limits.points = news.limits.quarters ? made.number(12.0) / 4.0 : made.number(4.0);
    news.limits.of = 3;
    if (call) {
        news.limitsId = id() * 8 + static_cast<std::uint64_t>(*call);
        news.limits.call = std::make_shared<LimitsCall>(
            LimitsCall{.kind = *call, .text = "Three strikes", .detail = "Turn 4"});
    }
    news.offTrack = made.chance(0.2);
    const bool raced = !made.chance(0.15);
    RaceState race;
    race.phase = std::array{Phase::Lights, Phase::Racing, Phase::Racing, Phase::Racing,
                            Phase::Finished}[made.pick(5.0)];
    race.lap = 1 + made.number(6.0);
    race.laps = made.chance(0.1) ? 0 : 1 + made.number(8.0);
    const std::size_t yellow = made.pick(5.0);
    race.yellow = yellow == 1 ? Yellow::Single : yellow == 2 ? Yellow::Double : Yellow::None;
    if (made.chance(0.3))
        race.blue = BlueFlags::Shown{.car = 2, .warned = made.chance(0.5)};
    if (made.chance(0.2)) {
        SafetyCar::Shown shown;
        shown.ending = made.chance(0.3);
        shown.spare = made.within(-1.5, 1.5);
        shown.grace = made.chance(0.5) ? 0.0 : 1.0;
        race.safetyCar = shown;
    }
    if (made.chance(0.15)) {
        YellowPasses::Shown owed;
        owed.car = 2;
        owed.isDouble = made.chance(0.5);
        owed.left = made.within(0.0, 9.0);
        owed.share = made.within(0.0, 1.0);
        race.owed = owed;
    }
    const std::size_t calls = made.pick(3.0);
    for (std::size_t i = 0; i < calls; i++) {
        const std::size_t which = made.pick(8.0);
        race.calls.push_back(madeCall(which, id()));
    }
    race.order.push_back({.car = 0, .player = true});
    PitReading pit;
    pit.phase = std::array{PitPhase::Track, PitPhase::Track, PitPhase::Approach, PitPhase::Lane,
                           PitPhase::Servicing}[made.pick(5.0)];
    pit.limitKmh = 80.0;
    pit.stops = made.number(3.0);
    pit.required = made.number(4.0);
    if (!made.chance(0.3))
        pit.toEntry = made.number(300.0);
    if (pit.toEntry)
        pit.entryOnRight = made.chance(0.5);
    if (raced)
        news.race = race;
    if (!made.chance(0.1))
        news.pit = pit;
    return news;
}

std::string nameOf(std::size_t car) {
    return "C" + std::to_string(car);
}

} // namespace

TEST_CASE("the blind spot and its arcs are the web version's") {
    check("blind", [](Made& made, Fingerprint& print) {
        std::vector<BesideCar> cars(made.pick(5.0));
        for (BesideCar& car : cars) {
            car.x = made.within(-6.0, 6.0);
            car.z = made.within(-7.0, 7.0);
        }
        const BlindSpot got = blindSpot(cars);
        print.add(got.left);
        print.add(got.right);
    });
    check("arcs", [](Made& made, Fingerprint& print) {
        std::vector<ScreenBox> boxes(made.pick(6.0));
        for (ScreenBox& box : boxes) {
            box.left = made.within(0.0, 200.0);
            box.top = made.within(-50.0, 900.0);
            box.right = box.left + made.within(0.0, 200.0);
            box.bottom = box.top + made.within(-20.0, 400.0);
        }
        const double screen = made.within(300.0, 1200.0);
        const auto got = arcBand(boxes, 60.0, 124.0, screen, made.within(100.0, 400.0));
        print.add(got ? got->top : -1.0);
        if (got)
            print.add(got->height);
    });
}

TEST_CASE("the scales, the stop's time and the brakes' word are the web version's") {
    check("scales", [](Made& made, Fingerprint& print) {
        const DialScale red = dialScale(made.chance(0.05) ? 0.0 : made.within(3000.0, 60000.0));
        const PitReading pit = madePit(made);
        const StopTime stop = stopTime(pit);
        std::optional<RaceState> race;
        if (const std::size_t phase = made.pick(4.0); phase > 0) {
            race.emplace();
            race->phase = std::array{Phase::Lights, Phase::Racing, Phase::Finished}[phase - 1];
        }
        print.add(gapBar(made.within(-15.0, 15.0)));
        const double kmh = made.within(-150.0, 150.0);
        print.add(limitBar(kmh, made.chance(0.1) ? 0.0 : made.within(40.0, 90.0)));
        print.add(red.top);
        print.add(red.step);
        addText(print, dialMark(red.step * (1.0 + made.number(5.0))));
        print.add(stop.seconds);
        print.add(stop.exact);
        const auto shown = made.chance(0.1) ? std::nullopt : std::optional(pit);
        print.add(pitPanelShown(shown, made.chance(0.5), race ? &*race : nullptr));
        const double urgency = made.within(0.8, 1.0);
        const bool autopilot = made.chance(0.2);
        const double speed = made.within(20.0, 100.0);
        print.add(brakeNow({.urgency = urgency}, autopilot, speed, made.within(0.0, 1.0)));
    });
}

TEST_CASE("the running order is the web version's") {
    check("lapTrends", [](Made& made, Fingerprint& print) {
        LapGapTrends trends;
        double laps = made.within(0.0, 1.0);
        std::uint64_t run = 0;
        for (int k = 0; k < 60; k++) {
            if (made.chance(0.02))
                run++;
            laps = made.chance(0.02) ? made.within(0.0, 2.0) : laps + made.within(0.0, 0.09);
            std::vector<std::size_t> cars;
            for (std::size_t car = 0; car < 3; car++)
                if (!made.chance(0.1))
                    cars.push_back(car);
            std::map<std::size_t, double> gaps;
            for (const std::size_t car : cars)
                gaps[car] = made.within(-3.0, 3.0);
            trends.sample(run, laps, gaps);
            for (std::size_t car = 0; car < 3; car++) {
                const auto got = trends.of(car, made.within(-3.0, 3.0));
                print.add(got ? static_cast<int>(*got) + 1 : 0);
            }
        }
    });
    check("order", [](Made& made, Fingerprint& print) {
        const std::size_t n = 1 + made.pick(24.0);
        for (const auto& row : gtOrder(n, made.pick(static_cast<double>(n))))
            print.add(row ? static_cast<double>(*row) : -1.0);
        print.add(-2.0);
    });
    check("passes", [](Made& made, Fingerprint& print) {
        Overtakes passes;
        RaceState race;
        for (std::size_t i = 0; i < 6; i++)
            race.order.push_back({.car = i, .player = i == 3});
        std::uint64_t run = 0;
        double now = 0.0;
        for (int k = 0; k < 40; k++) {
            now += made.within(100.0, 3000.0);
            if (made.chance(0.03))
                run++;
            race.phase = made.chance(0.05) ? Phase::Lights : Phase::Racing;
            const std::size_t swaps = made.pick(4.0);
            for (std::size_t j = 0; j < swaps; j++) {
                const std::size_t a = made.pick(5.0);
                std::swap(race.order[a], race.order[a + 1]);
            }
            for (RaceState::Standing& it : race.order) {
                it.s = made.within(0.0, 260.0);
                it.s += made.chance(0.5) ? 740.0 : 0.0;
                it.inPits = made.chance(0.05);
                it.out = made.chance(0.03);
                it.finished = made.chance(0.03);
                it.disqualified = made.chance(0.03);
            }
            passes.update(run, &race, kLength, now);
            const auto card = passes.now(now);
            print.add(card ? static_cast<double>(card->id) : 0.0);
            print.add(card ? static_cast<double>(card->car) : -1.0);
            print.add(static_cast<double>(passes.waiting()));
        }
    });
}

TEST_CASE("the start's countdown is the web version's") {
    check("start", [](Made& made, Fingerprint& print) {
        const auto one = [&made] {
            using Stage = Formation::Stage;
            const std::size_t stage = made.pick(4.0);
            RaceState race;
            race.phase =
                std::array{Phase::Lights, Phase::Racing, Phase::Racing, Phase::Finished}[made.pick(4.0)];
            race.lights = std::max(0, made.number(12.0) - 6);
            if (!made.chance(0.1))
                race.gridFor = made.within(-1.0, 12.0);
            if (stage > 0) {
                race.formation.emplace();
                race.formation->stage = stage == 1 ? Stage::Rolling : Stage::Ready;
                if (stage == 3)
                    race.formation->stage = std::array{Stage::One, Stage::Two, Stage::Three}[made.pick(3.0)];
            }
            std::optional<double> since;
            if (!made.chance(0.2))
                since = made.within(-100.0, 1500.0);
            return countdown(race, since);
        };
        const auto a = one();
        const auto b = one();
        for (const auto& v : {a, b}) {
            print.add(v ? static_cast<int>(v->kind) : -1);
            if (v)
                for (const int value : {v->ticks, v->full, v->number.value_or(-1)})
                    print.add(value);
        }
        print.add(static_cast<int>(countdownCue(a, b)));
        print.add(static_cast<int>(countdownCue(std::nullopt, b)));
    });
}

TEST_CASE("the times just driven are told as the web version does") {
    check("timings", [](Made& made, Fingerprint& print) {
        TimingEvents events;
        double now = 0.0;
        const auto some = [&made]() -> std::optional<double> {
            if (made.chance(0.3))
                return std::nullopt;
            return std::floor(made.within(20000.0, 20004.0));
        };
        BladeInputs in;
        in.currentSector = 1;
        int lap = 1;
        std::uint64_t run = 0;
        bool race = made.chance(0.5);
        for (int k = 0; k < 40; k++) {
            now += made.within(100.0, 2500.0);
            if (made.chance(0.5) && ++in.currentSector > 3) {
                in.currentSector = 1;
                lap++;
            }
            if (made.chance(0.04))
                run++;
            if (made.chance(0.04))
                race = !race;
            in.race.reset();
            if (race) {
                in.race.emplace();
                in.race->best = some();
            }
            in.outLap = made.chance(0.1);
            for (auto& best : in.bestSectorTimesMs)
                best = some();
            for (double& time : in.sectorTimesMs)
                time = some().value_or(0.0);
            in.bestLapTimeMs = some();
            in.lastLapTimeMs = some();
            events.update(run, lap, in, now);
            const auto& event = events.now();
            if (!event) {
                print.add(-1.0);
                continue;
            }
            print.add(static_cast<double>(event->id));
            print.add(event->sector);
            print.add(event->ms);
            print.add(event->gap.value_or(0.5));
            print.add(event->mark == Tone::Best ? 0 : event->mark == Tone::Gain ? 1 : 2);
        }
    });
}

TEST_CASE("the gear for a corner is the web version's") {
    check("gears", [](Made& made, Fingerprint& print) {
        GearHint hint;
        GearHint::Frame f;
        f.full = made.within(5000.0, 9000.0);
        f.gear = 1;
        for (int k = 0; k < 80; k++) {
            if (made.chance(0.4))
                f.gear = std::clamp(f.gear + (made.chance(0.55) ? 1 : -1), -1, 7);
            f.kmh = made.within(10.0, 280.0);
            f.rpm = made.chance(0.05) ? 0.0 : f.kmh * 160.0 / std::max(1, f.gear) + made.within(-50.0, 50.0);
            f.grip = made.chance(0.1) ? made.within(0.0, 1.0) : 1.0;
            f.slip = made.within(0.0, 0.33);
            f.corner.target = made.chance(0.1) ? 0.0 : made.within(40.0, 260.0);
            f.corner.urgency = made.within(0.0, 0.7);
            f.brake = made.within(0.0, 0.5);
            f.throttle = made.within(0.0, 1.0);
            f.autopilot = made.chance(0.05);
            print.add(hint.update(f).value_or(-1));
        }
    });
}

TEST_CASE("ACC-Like's list is the web version's") {
    check("lists", [](Made& made, Fingerprint& print) {
        RaceState race;
        const std::size_t n = 1 + made.pick(12.0);
        const std::size_t me = made.pick(static_cast<double>(n));
        for (std::size_t i = 0; i < n; i++) {
            RaceState::Standing it;
            it.car = i;
            it.player = i == me;
            it.s = made.within(0.0, kLength);
            it.distance = made.within(0.0, 4000.0);
            it.gap = made.within(0.0, 200.0);
            if (!made.chance(0.1))
                it.interval = made.within(0.0, 120.0);
            it.inPits = made.chance(0.1);
            it.out = made.chance(0.1);
            it.finished = made.chance(0.05);
            it.disqualified = made.chance(0.05);
            race.order.push_back(it);
        }
        std::optional<double> best;
        if (!made.chance(0.2))
            best = made.within(50000.0, 120000.0);
        std::optional<double> last;
        if (!made.chance(0.5))
            last = made.within(50000.0, 120000.0);
        const bool inPits = made.chance(0.2);
        const auto add = [&print](const std::vector<AccRow>& rows, bool road) {
            for (const AccRow& row : rows) {
                print.add(row.used ? static_cast<double>(row.car) : -1.0);
                if (!row.used)
                    continue;
                print.add(row.player);
                print.add(row.position);
                print.add(row.gap);
                print.add(row.laps);
                print.add(row.inPits);
                addText(print, accGap(row.gap, road));
            }
        };
        add(accRoad(race, kLength, best ? best : last, inPits), true);
        add(accOrder(race, made.chance(0.5) ? GapsTo::Leader : GapsTo::Player, inPits), false);
    });
    check("rates", [](Made& made, Fingerprint& print) {
        GapRates rates;
        double now = 0.0;
        double gap = made.within(-3.0, 3.0);
        int laps = 0;
        for (int k = 0; k < 60; k++) {
            now += made.chance(0.03) ? made.within(-2000.0, 7000.0) : made.within(10.0, 600.0);
            gap += made.within(-0.05, 0.05);
            if (made.chance(0.03))
                laps++;
            print.add(rates.update(7, gap, laps, now));
        }
    });
}

TEST_CASE("ACC-Like's fuel, colours and sizes are the web version's") {
    check("fuel", [](Made& made, Fingerprint& print) {
        std::optional<RaceState> race;
        if (!made.chance(0.2)) {
            race.emplace();
            race->phase =
                std::array{Phase::Lights, Phase::Racing, Phase::Racing, Phase::Finished}[made.pick(4.0)];
            race->laps = made.chance(0.1) ? 0 : 1 + made.number(20.0);
            race->lap = 1 + made.number(20.0);
        }
        std::optional<double> perLap;
        if (!made.chance(0.1))
            perLap = made.chance(0.05) ? 0.005 : made.within(0.5, 4.0);
        const double fuel = made.within(-0.2, 40.0);
        const AccFuel got = accFuel(fuel, perLap, race ? &*race : nullptr, made.within(-0.1, 1.1));
        print.add(got.laps.value_or(-1.0));
        print.add(got.margin.value_or(-99.0));
        print.add(got.low);
    });
    check("bands", [](Made& made, Fingerprint& print) {
        const double low = made.within(60.0, 90.0);
        print.add(static_cast<int>(tyreBand(made.within(50.0, 130.0), {low, low + 20.0})));
        print.add(static_cast<int>(brakeBand(made.within(100.0, 1100.0))));
        const double psi = made.within(20.0, 30.0);
        print.add(static_cast<int>(pressureBand(psi, made.within(23.0, 27.0))));
        print.add(static_cast<int>(wearBand(made.within(0.0, 100.0))));
    });
    check("fits", [](Made& made, Fingerprint& print) {
        AccShown shown;
        shown.session = made.chance(0.5);
        shown.banner = made.chance(0.5);
        shown.radar = std::array{0.0, 0.8, 1.0, 1.25}[made.pick(4.0)];
        const double width = made.within(700.0, 4000.0);
        print.add(accTopEnd(shown));
        print.add(accEdge(width));
        const double row = made.within(0.7, 1.6);
        print.add(accRadarLift(width, row, made.within(0.7, 2.0)).value_or(-1.0));
        const double size = made.within(0.7, 1.8);
        const double height = made.within(500.0, 2200.0);
        shown.force = made.chance(0.5);
        print.add(accFit(size, width, height, shown));
    });
}

TEST_CASE("ACC-Like's banner is the web version's") {
    const auto told = [](Fingerprint& print, const BannerItem* item) {
        // The web's kinds, in the tool's order
        constexpr std::array kKinds{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        print.add(item == nullptr ? -1 : kKinds[static_cast<std::size_t>(item->kind)]);
        if (item == nullptr)
            return;
        print.add(static_cast<int>(item->tone));
        print.add(item->lasts);
        print.add(item->priority);
        print.add(item->stops);
    };
    check("banner", [&told](Made& made, Fingerprint& print) {
        BannerQueue queue;
        std::uint64_t id = 0;
        double now = 0.0;
        News news = madeNews(made, [&id] { return ++id; });
        for (int k = 0; k < 25; k++) {
            now += made.within(50.0, 3000.0);
            if (made.chance(0.4))
                news = madeNews(made, [&] { return made.chance(0.2) ? id : ++id; });
            const auto items = bannerItems(news.told());
            for (const BannerItem& item : items)
                told(print, &item);
            const BannerQueue::View view = queue.update(now, items);
            told(print, view.item ? &*view.item : nullptr);
            print.add(static_cast<double>(view.waiting));
        }
    });
    check("words", [](Made& made, Fingerprint& print) {
        std::uint64_t id = 0;
        const News news = madeNews(made, [&id] { return ++id; });
        const auto items = bannerItems(news.told());
        const std::string key = made.chance(0.5) ? "L" : "";
        for (const BannerItem& item : items) {
            const BannerLine line = bannerLine(item, news.told(), SpeedUnit::Kmh, key, nameOf);
            std::string text = line.tag;
            for (const std::string& part :
                 {line.text, line.detail, line.number, line.meter ? line.meter->points : std::string()})
                if (!part.empty())
                    text += "|" + part;
            text += "/";
            text += std::array{"info", "caution", "loss", "gain",
                               "titanium"}[static_cast<std::size_t>(line.tone)];
            text += "/";
            if (line.meter && line.meter->points.empty())
                for (int i = 0; i < line.meter->of; i++)
                    text += i < line.meter->filled ? "x" : "o";
            text += "/";
            if (line.bar)
                text += js::toFixed(*line.bar, 3);
            addText(print, text);
            CHECK(line.icon.empty() != line.flag.empty());
        }
    });
}

TEST_CASE("the banner's box in miles") {
    LimitsReading limits;
    PitReading pit;
    pit.phase = PitPhase::Approach;
    pit.limitKmh = 80.0;
    pit.toEntry = 100.0;
    pit.entryOnRight = true;
    const BannerNews news{.limits = limits, .pit = &pit};
    const auto items = bannerItems(news);
    REQUIRE(items.size() == 1);
    const BannerLine line = bannerLine(items[0], news, SpeedUnit::Mph, "L", nameOf);
    CHECK(line.text == "Pit entry on the right · 330 ft");
    CHECK(line.number == "50 mph");
    CHECK(line.detail == "Limiter: L");
}
