// The track limits against the web's (tests/track_limits_reference.json, from
// tools/track-limits-reference.ts)
#include "sim/track_limits.hpp"

#include "sim/track_data.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

using namespace lcd;
using Json = nlohmann::json;
using Call = LimitsCall::Kind;
using Kind = TrackLimits::Verdict::Kind;
using Stage = LimitsReading::Pending::Stage;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/track_limits_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

template <class T> std::optional<T> maybe(const Json& value) {
    return value.is_null() ? std::nullopt : std::optional(value.get<T>());
}

const char* nameOf(Kind kind) {
    switch (kind) {
    case Kind::Warning:
        return "warning";
    case Kind::Penalty:
        return "penalty";
    case Kind::Cleared:
        return "cleared";
    case Kind::LapDeleted:
        return "lap_invalid";
    case Kind::NoAdvantage:
        return "no_advantage";
    case Kind::Disqualified:
        return "disqualified";
    }
    return "";
}

const char* nameOf(Call kind) {
    switch (kind) {
    case Call::Warning:
        return "warning";
    case Call::FinalWarning:
        return "final_warning";
    case Call::Penalty:
        return "penalty";
    case Call::Disqualified:
        return "disqualified";
    case Call::LapDeleted:
        return "lap_invalid";
    case Call::Cleared:
        return "cleared";
    case Call::NoAdvantage:
        return "no_advantage";
    }
    return "";
}

const char* nameOf(Stage stage) {
    return stage == Stage::Off ? "off" : stage == Stage::Judging ? "judging" : "give_back";
}

/// Once a second or so of driving on the road
LimitsFrame onRoad() {
    return {.seconds = 0.01, .s = 100.0, .throttle = 1.0, .halfWidth = 5.0, .speed = 40.0};
}

struct Driven {
    TrackLimits limits{5000.0};
    LimitsFrame f = onRoad();
    std::vector<TrackLimits::Verdict> verdicts;

    /// @param way the car's own, as a share of the lap's
    void go(double seconds, bool off, double way = 1.0) {
        f.offTrack = off;
        for (int i = 0; i < static_cast<int>(std::lround(seconds / f.seconds)); i++) {
            f.s += f.speed * f.seconds;
            f.x += f.speed * f.seconds * way;
            f.lapTime += f.seconds * 1000.0;
            if (const auto verdict = limits.watch(f))
                verdicts.push_back(*verdict);
        }
    }
};

} // namespace

TEST_CASE("a cut's points are the web's") {
    int checked = 0;
    for (const Json& c : reference()["points"]) {
        CAPTURE(c.dump());
        CHECK(cutPoints({.gained = maybe<double>(c["gainS"]),
                         .shorter = c["shortcutM"].get<double>(),
                         .throttle = c["offThrottleAvg"].get<double>(),
                         .braked = c["brakingZone"].get<bool>(),
                         .faster = c["speedGainMs"].get<double>(),
                         .bends = c["curvatureRad"].get<double>()}) == c["points"].get<double>());
        checked++;
    }
    CHECK(checked == 2500);
}

TEST_CASE("the next lap goes too from where the web has it") {
    int checked = 0;
    for (const Json& c : reference()["corners"]) {
        std::vector<Turn> turns;
        for (const Json& s : c["turns"])
            turns.emplace_back().s = s.get<double>();
        const double from = lastCornerFrom(c["length"].get<double>(), turns, c["climb"].get<bool>());
        CAPTURE(c.dump());
        if (c["from"].is_null())
            CHECK(std::isinf(from));
        else
            CHECK(from == c["from"].get<double>());
        checked++;
    }
    CHECK(checked == 200);
}

TEST_CASE("a stretch takes as long as in the web") {
    const auto speeds = reference()["speeds"].get<std::vector<double>>();
    int checked = 0;
    for (const Json& c : reference()["stretches"]) {
        CAPTURE(c.dump());
        CHECK(secondsBetween(speeds, 1500.0, c["from"].get<double>(), c["to"].get<double>()) ==
              c["seconds"].get<double>());
        checked++;
    }
    CHECK(checked == 300);
}

/// The web's judgement of made-up drives
static void judge(const char* drives, int count) {
    constexpr double kLength = 1500.0;
    const auto speeds = reference()["speeds"].get<std::vector<double>>();
    int events = 0;
    int readings = 0;
    int number = 0;
    for (const Json& made : reference()[drives]) {
        CAPTURE(number);
        number++;
        TrackLimits::Compare compare;
        if (made["compared"].get<bool>())
            compare = [&speeds](double from, double to) -> std::optional<double> {
                return secondsBetween(speeds, kLength, from, to);
            };
        TrackLimits limits(kLength, compare);
        if (made["race"].get<bool>())
            limits.reset(limitsRules(
                "gt3", drives == std::string_view("classic") ? "classic" : made["preset"].get<std::string>(),
                made["limits"].get<std::string>()));
        else
            limits.reset();
        const double cornerFrom = made["cornerFrom"].get<double>();
        LimitsFrame f{.s = made["start"].get<double>()};
        const auto rule = maybe<std::string>(made["wallRule"]);
        f.wallRule = !rule            ? LimitsFrame::WallRule::None
                     : *rule == "run" ? LimitsFrame::WallRule::Run
                                      : LimitsFrame::WallRule::Lap;
        int step = 0;
        std::size_t event = 0;
        std::size_t reading = 0;
        bool alike = true;
        const Json backs = made.value("backs", Json::array());
        std::size_t wentBack = 0;
        int piece = 0;
        for (const Json& p : made["pieces"]) {
            const int steps = p[0].get<int>();
            f.seconds = p[1].get<double>();
            f.speed = p[2].get<double>();
            f.s += p[3].get<double>();
            if (f.s < 0.0)
                f.s += kLength;
            const double way = p[4].get<double>();
            f.offTrack = p[5].get<bool>();
            f.throttle = p[6].get<double>();
            f.brake = p[7].get<double>();
            f.lateral = p[8].get<double>();
            f.curvature = p[9].get<double>();
            f.halfWidth = p[10].get<double>();
            f.behindBest = maybe<double>(p[11]);
            const double slower = p[12].get<double>();
            f.position = maybe<std::size_t>(p[13]);
            const int wall = p[14].get<int>();
            f.judged = p[15].get<bool>();
            const int touched = p[16].get<int>();
            std::vector<LimitsRival> rivals;
            f.rivals.reset();
            if (!p[17].is_null()) {
                for (const Json& other : p[17]) {
                    const int wrong = other[1].get<int>();
                    const std::size_t place = rivals.size() + 1;
                    rivals.push_back({.car = other[0].get<std::size_t>(),
                                      .position = place >= *f.position ? place + 1 : place,
                                      .inPits = (wrong & 1) != 0,
                                      .out = (wrong & 6) != 0,
                                      .offTrack = (wrong & 8) != 0,
                                      .hazard = (wrong & 16) != 0,
                                      .speed = maybe<double>(other[2])});
                }
                f.rivals = rivals;
            }
            for (int i = 0; i < steps && alike; i++, step++) {
                const double moved = f.speed * f.seconds;
                f.s += moved;
                f.x += moved * way;
                f.lapTime += f.seconds * 1000.0;
                if (f.s >= kLength) {
                    f.s -= kLength;
                    f.lap++;
                    f.lapTime = 0.0;
                }
                if (wall > 0 && i % wall == 0)
                    f.wall += f.seconds;
                if (f.behindBest)
                    *f.behindBest += slower * f.seconds;
                f.lastCorner = f.s >= cornerFrom;
                f.touched = i == touched;
                const auto verdict = limits.watch(f);
                const Json& wanted = made["events"];
                const bool due = event < wanted.size() && wanted[event][0].get<int>() == step;
                CAPTURE(step);
                REQUIRE(verdict.has_value() == due);
                if (due) {
                    REQUIRE(std::string(nameOf(verdict->kind)) == wanted[event][1].get<std::string>());
                    REQUIRE(verdict->lap == wanted[event][2].get<int>());
                    event++;
                    events++;
                }
                if (reading >= made["readings"].size() || made["readings"][reading][0].get<int>() != step)
                    continue;
                const Json& it = made["readings"][reading++];
                readings++;
                CAPTURE(it.dump());
                const LimitsReading now = limits.reading();
                alike = now.points == it[1].get<double>() && now.of == it[2].get<int>() &&
                        now.quarters == it[3].get<bool>() && now.strikes == it[4].get<int>() &&
                        now.penalty == it[5].get<double>() && now.pending.has_value() == !it[6].is_null() &&
                        (now.call != nullptr) == !it[7].is_null() &&
                        limits.undecided() == it[8].get<bool>() && limits.disqualified() == it[9].get<bool>();
                CHECK(alike);
                if (alike && now.pending) {
                    CHECK(std::string(nameOf(now.pending->stage)) == it[6][0].get<std::string>());
                    CHECK(now.pending->gained == maybe<double>(it[6][1]));
                    CHECK(now.pending->place == maybe<std::size_t>(it[6][2]));
                    CHECK(now.pending->progress == it[6][3].get<double>());
                    CHECK(now.pending->left == it[6][4].get<double>());
                }
                if (alike && now.call) {
                    CHECK(std::string(nameOf(now.call->kind)) == it[7][0].get<std::string>());
                    CHECK(now.call->text == it[7][1].get<std::string>());
                    CHECK(now.call->detail == it[7][2].get<std::string>());
                }
            }
            if (wentBack < backs.size() && backs[wentBack][0].get<int>() == piece) {
                const Json& to = backs[wentBack++];
                f.lap -= to[2].get<bool>() ? 1 : 0;
                f.s = to[4].get<double>();
                limits.goBack({.seconds = to[1].get<double>(),
                               .overLine = to[2].get<bool>(),
                               .lastCorner = to[3].get<bool>()});
            }
            piece++;
        }
        CHECK(event == made["events"].size());
        CHECK(reading == made["readings"].size());
    }
    CHECK(number == count);
    CHECK(events > 1000);
    CHECK(readings > 3000);
}

TEST_CASE("race control judges a room's race by its older rules as the web's does") {
    judge("classic", 200);
}

TEST_CASE("race control judges the player's driving as the web's does") {
    judge("drives", 260);
}

TEST_CASE("race control judges a car put back to an earlier moment as the web's does") {
    judge("back", 200);
}

TEST_CASE("a race's rules go by the car, unless the player picks them") {
    using Scoring = LimitsRules::Scoring;
    CHECK(limitsRules("f1", "auto", "auto") == LimitsRules{Scoring::Strikes, 4});
    CHECK(limitsRules("fs", "auto", "auto") == LimitsRules{Scoring::Strikes, 4});
    CHECK(limitsRules("gt3", "auto", "auto") == LimitsRules{Scoring::Points, 5});
    CHECK(limitsRules("gt3", "open_wheel", "auto") == LimitsRules{Scoring::Strikes, 4});
    CHECK(limitsRules("f1", "endurance_sprint", "auto") == LimitsRules{Scoring::Points, 5});
    CHECK(limitsRules("f1", "auto", "off").scoring == Scoring::Off);
    CHECK(limitsRules("f1", "classic", "off").scoring == Scoring::Off);
    CHECK(limitsRules("f1", "classic", "auto") == LimitsRules{Scoring::Classic, 3});
}

TEST_CASE("outside a race a lap is gone once the car is off, and the rest of it is one mistake") {
    Driven car;
    car.go(1.0, false);
    car.go(2.0, true);
    car.go(1.0, false);
    REQUIRE(car.verdicts.size() == 1);
    CHECK(car.verdicts.front().costsLap());
    CHECK(car.limits.reading().strikes == 1);
    CHECK(car.limits.reading().of == 3);
    CHECK(car.limits.penalty() == 0.0);
    car.limits.reset();
    CHECK(car.limits.reading().strikes == 0);
    CHECK(!car.limits.reading().call);
}

TEST_CASE("in a race a slow way back costs nothing, and a short cut a penalty") {
    Driven car;
    car.limits.reset(LimitsRules{});
    car.go(1.0, false);
    car.f.throttle = 0.2;
    car.go(1.0, true);
    CHECK(car.limits.undecided());
    car.go(2.0, false);
    REQUIRE(car.verdicts.size() == 1);
    CHECK(car.verdicts.back().kind == Kind::NoAdvantage);
    CHECK(!car.verdicts.back().costsLap());
    CHECK(!car.limits.undecided());

    // 40 m of road in 20 m
    car.f.throttle = 1.0;
    car.go(1.0, true, 0.5);
    car.go(2.0, false);
    REQUIRE(car.verdicts.size() == 2);
    CHECK(car.verdicts.back().kind == Kind::Penalty);
    CHECK(car.limits.penalty() == 5.0);
}

TEST_CASE("in a race a place counts only if it was taken from a car that races") {
    // It goes off behind car 4 and comes back before it
    LimitsRival other{.car = 4, .position = 1, .speed = 40.0};
    Driven car;
    car.limits.reset(LimitsRules{});
    car.f.position = 2;
    car.f.rivals = {&other, 1};
    car.f.throttle = 0.2;
    car.go(3.0, false);
    const auto passes = [&](double off) {
        car.go(off, true);
        other.position = 2;
        car.f.position = 1;
        car.go(2.0, false);
        return car.limits.reading().pending && car.limits.reading().pending->stage == Stage::GiveBack;
    };
    SUBCASE("it does") {
        CHECK(passes(1.0));
        SUBCASE("until that one is before it again") {
            other.position = 1;
            car.f.position = 2;
        }
        SUBCASE("until that one is out of the race") {
            other.out = true;
        }
        car.go(1.0, false);
        CHECK_FALSE(car.limits.undecided());
        CHECK(car.limits.penalty() == 0.0);
    }
    SUBCASE("not one in the pits") {
        other.inPits = true;
        CHECK_FALSE(passes(1.0));
    }
    SUBCASE("not one that is out") {
        other.out = true;
        CHECK_FALSE(passes(1.0));
    }
    SUBCASE("not one that is off too") {
        other.offTrack = true;
        CHECK_FALSE(passes(1.0));
    }
    SUBCASE("not one that stands across the road") {
        other.hazard = true;
        CHECK_FALSE(passes(1.0));
    }
    SUBCASE("not one that crawls") {
        other.speed = 7.9;
        CHECK_FALSE(passes(1.0));
    }
    SUBCASE("nor if another car pushed it off") {
        car.f.touched = true;
        car.go(0.01, false);
        car.f.touched = false;
        SUBCASE("just before") {
            car.go(1.8, false);
            CHECK_FALSE(passes(1.0));
        }
        SUBCASE("but not long before") {
            car.go(2.2, false);
            CHECK(passes(1.0));
        }
    }
}

TEST_CASE("in a race whoever rides along a wall pays every three seconds") {
    Driven car;
    car.limits.reset(LimitsRules{});
    car.go(1.0, false);
    const auto rides = [&](double seconds) {
        const std::size_t before = car.verdicts.size();
        for (double t = 0.0; t < seconds; t += 0.1) {
            car.f.wall += 0.01;
            car.go(0.1, false);
        }
        return car.verdicts.size() - before;
    };
    CHECK(rides(2.5) == 1);
    CHECK(rides(1.0) == 1);
    CHECK(rides(6.0) == 2);
    car.go(4.0, false);
    // Free where nobody judges it, and a new touch for whoever is still there afterwards
    car.f.judged = false;
    CHECK(rides(4.0) == 0);
    car.f.judged = true;
    CHECK(rides(5.0) == 2);
}
