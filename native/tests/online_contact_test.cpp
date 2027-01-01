#include "content/car_file.hpp"
#include "sim/online_contact.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <vector>

/// Touches between players, against the web's own code to the last bit (tools/online-contact-reference.ts)
namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) /
                         "native/tests/online_contact_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

std::optional<double> maybe(const Json& value) {
    return value.is_null() ? std::nullopt : std::optional(value.get<double>());
}

lcd::GuardBody guarded(const Json& row) {
    return {.at = {row[0], row[1]}, .velocity = {row[2], row[3]}, .brake = maybe(row[4])};
}

lcd::Quaternion turned(const Json& q) {
    return {q[0], q[1], q[2], q[3]};
}

} // namespace

TEST_CASE("online contact: a car lets the others through as on the web") {
    using Why = lcd::OwnSafety::Why;
    const std::vector<Why> whys{Why::None, Why::JustPut, Why::Pits, Why::Paused, Why::Away};
    std::vector<int> seen(whys.size());
    for (const Json& run : reference().at("safety")) {
        lcd::OwnSafety safety;
        double before = 0.0;
        for (const Json& part : run) {
            const double step = part["step"];
            const double each = step > 0.0 ? step : 0.0;
            // The tool's clock is in ms
            const double end = part["now"].get<double>() / 1000.0;
            const double begin = end - each * 20.0;
            if (part["order"] == "put")
                safety.put(before == 0.0 ? begin : before);
            if (part["order"] == "clear")
                safety.clear();
            before = end;
            for (std::size_t i = 0; i < 20; i++) {
                const Why why = safety.update(
                    {.now = begin + each * static_cast<double>(i + 1),
                     .seconds = step,
                     .paused = part["paused"],
                     .inPits = part["inPitlane"],
                     .speed = part["speed"],
                     .driven = part["driven"],
                     .heldOnGrid = part["held"],
                     .nearest = maybe(part["nearest"]).value_or(std::numeric_limits<double>::infinity())});
                const auto said = part["said"][i].get<std::size_t>();
                CHECK(why == whys.at(said));
                seen[said]++;
            }
        }
    }
    for (const int times : seen)
        CHECK(times > 20);
}

TEST_CASE("online contact: a car is a danger when it is one on the web") {
    std::vector<int> seen(4);
    for (const Json& run : reference().at("hazards")) {
        lcd::OwnHazard hazard;
        for (const Json& part : run["parts"])
            for (std::size_t i = 0; i < part["at"].size(); i++) {
                lcd::OwnHazard::Now now{.speed = part["speed"],
                                        .s = part["at"][i],
                                        .lapLength = run["lap"],
                                        .offTrack = part["off"],
                                        .usual = {}};
                if (!part["usual"].is_null())
                    now.usual = [&part] { return std::optional(part["usual"].get<double>()); };
                hazard.update(part["step"], now);
                const int is = (hazard.told() ? 1 : 0) + (hazard.lets() ? 2 : 0);
                CHECK(is == part["said"][i].get<int>());
                seen[static_cast<std::size_t>(is)]++;
            }
    }
    CHECK(seen[0] > 100);
    CHECK(seen[1] > 100);
    CHECK(seen[3] > 100);
}

TEST_CASE("online contact: fair play between two cars is the web's") {
    int rams = 0;
    for (const Json& run : reference().at("pairs")) {
        lcd::PairGuard pair;
        lcd::ClearHold hold;
        for (const Json& it : run) {
            const lcd::GuardBody own = guarded(it["own"]);
            const lcd::GuardBody other = guarded(it["other"]);
            CHECK(pair.update(own, other, it["lets"], it["hazard"]) == it["said"][0].get<bool>());
            CHECK(pair.rammed() == it["said"][1].get<bool>());
            CHECK(hold.holds("x", own.at, other.at) == it["said"][2].get<bool>());
            rams += pair.rammed() ? 1 : 0;
        }
    }
    CHECK(rams > 150);
}

TEST_CASE("online contact: fair play knows each car by itself") {
    lcd::ContactGuard guard;
    const lcd::GuardBody own{.at = {0.0, 0.0}, .velocity = {0.0, 50.0}, .brake = 0.0};
    const lcd::GuardBody far{.at = {0.0, 20.0}, .velocity = {0.0, 50.0}, .brake = 0.0};
    const lcd::GuardBody rammed{.at = {0.0, 8.0}, .velocity = {0.0, 20.0}, .brake = 0.0};
    CHECK_FALSE(guard.keepsApart("a", own, far, false));
    CHECK(guard.keepsApart("b", own, rammed, false));
    CHECK(guard.rammed("b"));
    CHECK_FALSE(guard.rammed("a"));
    CHECK_FALSE(guard.rammed("c"));
    // Nobody is touched by a car that is a danger itself
    for (int i = 0; i < 10; i++)
        guard.own.update(0.1, {.speed = 0.0, .s = 5.0, .lapLength = 1000.0, .offTrack = false, .usual = {}});
    CHECK(guard.own.lets());
    CHECK(guard.keepsApart("a", own, far, false));

    lcd::ClearHold hold;
    CHECK_FALSE(hold.holds("a", {0.0, 0.0}, {9.0, 0.0}));
    CHECK(hold.holds("b", {0.0, 0.0}, {2.0, 0.0}));
    CHECK_FALSE(hold.holds("a", {0.0, 0.0}, {2.0, 0.0}));
}

TEST_CASE("online contact: the first lap's truce ends where the web's does") {
    int counted = 0;
    for (const Json& it : reference().at("truces")) {
        CHECK(lcd::inOpeningTruce(it[0], it[2]) == it[3].get<bool>());
        const std::optional<int> count = lcd::truceCountdown(it[0], it[1], it[2]);
        CHECK(count == (it[4].is_null() ? std::nullopt : std::optional(it[4].get<int>())));
        counted += count ? 1 : 0;
    }
    CHECK(counted > 30);
    CHECK_FALSE(lcd::truceCountdown(4000.0, std::numeric_limits<double>::quiet_NaN(), 5000.0));
}

TEST_CASE("online contact: two cars touch when the web's do") {
    const Json& said = reference().at("verdicts");
    REQUIRE(said.size() == 1u << 13);
    for (unsigned n = 0; n < said.size(); n++) {
        const auto bit = [n](unsigned i) { return (n >> i & 1u) != 0; };
        std::optional<lcd::TouchRules::Race> race;
        if (bit(7))
            race = {.same = bit(8),
                    .racing = bit(9),
                    .finished = bit(11),
                    .open = bit(10),
                    .keptApart = bit(12),
                    .rammed = bit(12) && bit(6) != bit(3)};
        const lcd::TouchVerdict v = lcd::judgeTouch(
            {.ghosts = bit(0), .ownLets = bit(1)},
            {.ready = !bit(2), .silent = bit(3), .faltering = bit(4), .hazard = bit(5), .inPits = bit(6)},
            race);
        CAPTURE(n);
        CHECK((v.solid ? 1 : 0) + (v.ghost ? 2 : 0) == said[n].get<int>());
    }
}

TEST_CASE("online contact: a car takes its own half of a touch as on the web") {
    std::size_t touched = 0;
    for (const Json& it : reference().at("touches")) {
        const Json& own = it["own"];
        const lcd::GroundPoint nose = lcd::noseOf(turned(own["q"]));
        const double forwards = own["forwards"];
        const double left = own["left"];
        const lcd::ContactBody me{
            .at = {own["at"][0], own["at"][2]},
            .height = own["at"][1],
            .forward = nose,
            .velocity = {forwards * nose.x + left * nose.z, forwards * nose.z - left * nose.x},
            .turning = -own["turning"].get<double>(),
            .mass = own["mass"],
            .yawInertia = own["inertia"],
            .box = {.halfLength = own["box"][0], .halfWidth = own["box"][1], .ahead = own["box"][2]}};
        const Json& other = it["other"];
        lcd::ContactBody them{.at = {other["at"][0], other["at"][2]},
                              .height = other["at"][1],
                              .forward = lcd::noseOf(turned(other["q"])),
                              .velocity = {other["velocity"][0], other["velocity"][1]},
                              .turning = -other["turning"].get<double>(),
                              // The web's of a car whose model it doesn't know
                              .mass = 778.0,
                              .yawInertia = 1120.0,
                              .box = {}};
        if (!other["model"].is_null()) {
            const lcd::CarData& car = lcd::ownCar(other["model"].get<std::string>());
            them.mass = car.chassis.mass;
            them.yawInertia = car.chassis.yawInertia;
            them.box = lcd::contactBoxOf(car, car.compounds[car.fitted[0]]);
        }
        const std::optional<lcd::Shove> shove = lcd::shoveFrom(me, them, it["step"]);
        const Json& said = it["shove"];
        REQUIRE(shove.has_value() == !said.is_null());
        if (!shove)
            continue;
        touched++;
        CHECK(shove->move.x == said[0].get<double>());
        CHECK(shove->move.z == said[1].get<double>());
        CHECK(shove->velocity.x == said[2].get<double>());
        CHECK(shove->velocity.z == said[3].get<double>());
        CHECK(shove->turning == said[4].get<double>());
    }
    CHECK(touched > 200);
}
