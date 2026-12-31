#include "sim/flags.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <vector>

/// The flags' rules one by one, in round numbers. That they fall as in the web race after race,
/// computer_drivers_test.cpp compares.
namespace {

using namespace lcd;

constexpr double kStep = 0.1;
constexpr double kLap = 4000.0;

/// @returns after how many seconds it is so, the first time
std::optional<double> when(double seconds, const std::function<bool()>& step) {
    for (int i = 1; i * kStep < seconds; i++)
        if (step())
            return i * kStep;
    return {};
}

using Call = SafetyCar::Call;

/// A race with the safety car's moments, and when each call came
struct SafetyCarRace {
    SafetyCar car;
    Dice dice{5};
    SafetyCar::Moment moment{.seconds = kStep};
    std::vector<std::pair<Call, double>> calls{};

    void drive(double until) {
        while (moment.now < until) {
            moment.now += kStep;
            for (const Call call : car.update(moment, dice))
                calls.emplace_back(call, moment.now);
        }
    }
    std::optional<double> first(Call call) const {
        const auto it = std::ranges::find(calls, call, &std::pair<Call, double>::first);
        return it == calls.end() ? std::nullopt : std::optional(it->second);
    }
    auto count(Call call) const { return std::ranges::count(calls, call, &std::pair<Call, double>::first); }
};

} // namespace

TEST_CASE("a yellow is out from 350 m before a car in the way to 40 m past it, over the line too") {
    YellowZones zones;
    CHECK(zones.at(100.0) == Yellow::None);
    zones.update(kStep, std::vector{YellowZones::Danger{.car = 2, .s = 100.0}}, kLap);
    for (const auto& [s, out] : {std::pair(100.0, true), std::pair(139.0, true), std::pair(141.0, false),
                                 std::pair(3751.0, true), std::pair(3749.0, false), std::pair(2000.0, false)}) {
        CAPTURE(s);
        CHECK((zones.at(s) == Yellow::Single) == out);
    }
    // It isn't held up by itself
    CHECK(zones.at(100.0, 2) == Yellow::None);
    CHECK(zones.isOutFor(2));
    CHECK(!zones.isOutFor(1));
    zones.update(kStep, {}, kLap);
    CHECK(zones.at(100.0) == Yellow::None);
}

TEST_CASE("it is a double one for a car that stands, or for two together, and not at once") {
    using Danger = YellowZones::Danger;
    for (const std::vector<Danger>& cause :
         {std::vector{Danger{.car = 1, .s = 500.0, .grave = true}},
          std::vector{Danger{.car = 1, .s = 500.0}, Danger{.car = 2, .s = 700.0}}}) {
        YellowZones zones;
        const auto rises = when(3.0, [&] {
            zones.update(kStep, cause, kLap);
            return zones.at(480.0) == Yellow::Double;
        });
        REQUIRE(rises);
        CHECK(*rises == doctest::Approx(0.5).epsilon(0.25));
        // Still in the way, but not so badly
        const auto falls = when(5.0, [&] {
            zones.update(kStep, std::vector{Danger{.car = 1, .s = 500.0}}, kLap);
            return zones.at(480.0) == Yellow::Single;
        });
        REQUIRE(falls);
        CHECK(*falls == doctest::Approx(2.0).epsilon(0.1));
    }
    YellowZones apart;
    for (int i = 0; i < 30; i++)
        apart.update(kStep, std::vector{Danger{.car = 1, .s = 500.0}, Danger{.car = 2, .s = 760.0}}, kLap);
    CHECK(apart.at(480.0) == Yellow::Single);
}

TEST_CASE("the safety car comes out for a wreck, or a double yellow that lasts, and goes in when all is clear") {
    SafetyCarRace race;
    race.moment.wreck = true;
    race.drive(14.8);
    CHECK(race.calls.empty()); // too early
    race.drive(20.0);
    REQUIRE(race.first(Call::Out));
    CHECK(*race.first(Call::Out) == doctest::Approx(15.0).epsilon(0.02));
    race.drive(25.0);
    race.moment.wreck = false;
    race.drive(28.0);
    CHECK(!race.first(Call::Ending));
    CHECK(race.car.isOut());
    CHECK(!race.car.shown()->ending);
    race.drive(70.0);
    REQUIRE(race.first(Call::Ending));
    REQUIRE(race.first(Call::In));
    CHECK(*race.first(Call::Ending) - *race.first(Call::Out) == doctest::Approx(14.0).epsilon(0.02));
    const double ends = *race.first(Call::In) - *race.first(Call::Ending);
    CHECK(ends >= 9.99);
    CHECK(ends <= 15.2);
    CHECK(!race.car.shown());
    // Not again soon
    const double in = *race.first(Call::In);
    race.moment.wreck = true;
    race.drive(in + 88.0);
    CHECK(race.count(Call::Out) == 1);
    race.drive(in + 92.0);
    CHECK(race.count(Call::Out) == 2);

    SafetyCarRace lasting;
    lasting.drive(40.0);
    lasting.moment.doubleYellow = true;
    lasting.drive(46.0);
    CHECK(!lasting.car.isOut());
    lasting.drive(47.0);
    CHECK(lasting.car.isOut());
    // At the longest
    lasting.drive(100.0);
    CHECK(*lasting.first(Call::Ending) - *lasting.first(Call::Out) == doctest::Approx(30.0).epsilon(0.02));

    SafetyCarRace late;
    late.moment.closing = late.moment.wreck = true;
    late.drive(60.0);
    CHECK(late.calls.empty());
}

TEST_CASE("behind the safety car 65 % of a car's own speed keeps the time to spare, more eats it up") {
    CHECK(safetyCarSpeed(180.0) == doctest::Approx(32.5));
    CHECK(safetyCarSpeed(50.0) == doctest::Approx(18.0));
    CHECK(safetyCarSpeed(400.0) == doctest::Approx(60.0));
    const auto drives = [](double share) {
        SafetyCarRace race;
        race.moment.wreck = race.moment.judged = true;
        race.moment.speed = safetyCarSpeed(race.moment.own) * share;
        race.drive(35.0);
        return race;
    };
    const SafetyCarRace fits = drives(1.0);
    CHECK(fits.car.shown()->spare == doctest::Approx(1.2));
    CHECK(fits.car.shown()->speed == doctest::Approx(117.0));
    CHECK(fits.count(Call::TooFast) == 0);
    CHECK(drives(0.5).car.shown()->spare > 5.0);
    const SafetyCarRace fast = drives(1.5);
    CHECK(fast.car.shown()->spare < -5.0);
    REQUIRE(fast.count(Call::TooFast) == 2);
    // 1.7 s down after 3.4 s, but with 4 s of grace, and 3 s of it allowed
    CHECK(*fast.first(Call::TooFast) - *fast.first(Call::Out) == doctest::Approx(7.0).epsilon(0.03));
}

TEST_CASE("whoever is passed under a yellow gets the place back, or it costs time") {
    using Kind = YellowPasses::Call::Kind;
    using Rival = YellowPasses::Rival;
    const auto passes = [](Yellow flag, bool free, double after, bool gone = false) {
        YellowPasses out;
        std::vector<YellowPasses::Call> calls;
        const auto step = [&](double rival, Yellow now, bool isGone) {
            const std::vector rivals{Rival{.car = 3, .distance = rival, .free = free, .gone = isGone}};
            for (const auto& call : out.update(kStep, 1000.0, rivals, now, true))
                calls.push_back(call);
        };
        step(1005.0, flag, false);
        step(998.0, flag, false);
        for (int i = 0; i < 250; i++)
            step(after, Yellow::None, gone);
        return calls;
    };
    CHECK(passes(Yellow::None, false, 990.0).empty());
    CHECK(passes(Yellow::Single, true, 990.0).empty());
    const auto back = passes(Yellow::Single, false, 1003.0);
    REQUIRE(back.size() == 2);
    CHECK(back[0].kind == Kind::GiveBack);
    CHECK(back[0].car == 3);
    CHECK(!back[0].isDouble);
    CHECK(back[1].kind == Kind::Returned);
    const auto kept = passes(Yellow::Single, false, 1001.0); // not far enough
    REQUIRE(kept.size() == 2);
    CHECK(kept[1].kind == Kind::Penalty);
    CHECK(kept[1].seconds == 5.0);
    const auto worse = passes(Yellow::Double, false, 990.0);
    REQUIRE(worse.size() == 2);
    CHECK(worse[0].isDouble);
    CHECK(worse[1].seconds == 10.0);
    CHECK(passes(Yellow::Single, false, 990.0, true).size() == 1);
}

TEST_CASE("a place owed says how long there is") {
    YellowPasses passes;
    const auto step = [&](double rival) {
        passes.update(kStep, 1000.0, std::vector{YellowPasses::Rival{.car = 3, .distance = rival}},
                      Yellow::Single, true);
    };
    step(1005.0);
    CHECK(!passes.shown());
    step(995.0);
    REQUIRE(passes.shown());
    CHECK(passes.owes(3));
    CHECK(passes.shown()->share == 1.0);
    for (int i = 0; i < 80; i++)
        step(995.0);
    CHECK(passes.shown()->left == doctest::Approx(9.9));
    CHECK(passes.shown()->share == doctest::Approx(0.66));
}

TEST_CASE("a flashback takes back the passes made since, and starts the others' way back anew") {
    using Kind = YellowPasses::Call::Kind;
    YellowPasses passes;
    const auto step = [&](double third, double fourth, Yellow flag = Yellow::None) {
        return passes.update(kStep, 1000.0,
                             std::vector{YellowPasses::Rival{.car = 3, .distance = third},
                                         YellowPasses::Rival{.car = 4, .distance = fourth}},
                             flag, true);
    };
    step(1005.0, 1005.0);
    step(995.0, 1005.0, Yellow::Single);
    for (int i = 0; i < 50; i++)
        step(995.0, 1005.0);
    step(995.0, 995.0, Yellow::Single);
    // Nearly back before the first, for a moment
    for (int i = 0; i < 4; i++)
        step(1003.0, 995.0);
    REQUIRE(passes.owes(3));
    REQUIRE(passes.owes(4));
    const double before = passes.shown()->left;
    passes.goBack(2.0);
    CHECK(passes.owes(3));
    CHECK(!passes.owes(4));
    CHECK(passes.shown()->left == doctest::Approx(before + 2.0).epsilon(0.001));
    // Who was ahead isn't known: no pass yet
    CHECK(step(1003.0, 995.0, Yellow::Single).empty());
    CHECK(!passes.owes(4));
    for (int i = 0; i < 3; i++)
        CHECK(step(1003.0, 995.0).empty());
    CHECK(passes.owes(3));
    bool returned = false;
    for (int i = 0; i < 5; i++)
        for (const auto& call : step(1003.0, 995.0))
            returned = returned || call.kind == Kind::Returned;
    CHECK(returned);
}

TEST_CASE("the blue flag is out for a car about to lap the player, warns, and then costs time") {
    CHECK(BlueFlags::shows(80.0, 70.0));
    CHECK(!BlueFlags::shows(80.0, 60.0)); // over 1.2 s behind
    CHECK(!BlueFlags::shows(91.0, 90.0));
    CHECK(!BlueFlags::shows(-1.0, 60.0));
    BlueFlags flags;
    std::vector<std::pair<double, double>> calls;
    for (int i = 1; i <= 250; i++) {
        const std::vector lappers{BlueFlags::Lapper{.car = 4, .behind = 60.0, .speed = 60.0},
                                  BlueFlags::Lapper{.car = 5, .behind = 300.0, .speed = 60.0}};
        for (const BlueFlags::Call& call : flags.update(kStep, lappers)) {
            CHECK(call.car == 4);
            calls.emplace_back(i * kStep, call.seconds);
        }
        CHECK(flags.shown()->car == 4);
        CHECK(flags.shown()->warned == !calls.empty());
    }
    REQUIRE(calls.size() == 3);
    CHECK(calls[0].first == doctest::Approx(6.0).epsilon(0.02));
    CHECK(calls[0].second == 0.0);
    CHECK(calls[1].first == doctest::Approx(14.0).epsilon(0.02));
    CHECK(calls[1].second == 5.0);
    CHECK(calls[2].first == doctest::Approx(24.0).epsilon(0.02));
    // It stays a little longer, and is gone with the car
    flags.update(kStep, std::vector{BlueFlags::Lapper{.car = 4, .behind = 100.0, .speed = 60.0}});
    CHECK(flags.shown());
    flags.update(kStep, std::vector{BlueFlags::Lapper{.car = 4, .behind = 130.0, .speed = 90.0}});
    CHECK(!flags.shown());
    // 1.8 s behind, no more
    for (const auto& [speed, stays] : {std::pair(56.0, true), std::pair(55.0, false)}) {
        flags.update(kStep, std::vector{BlueFlags::Lapper{.car = 4, .behind = 50.0, .speed = 60.0}});
        flags.update(kStep, std::vector{BlueFlags::Lapper{.car = 4, .behind = 100.0, .speed = speed}});
        CHECK(flags.shown().has_value() == stays);
    }
}
