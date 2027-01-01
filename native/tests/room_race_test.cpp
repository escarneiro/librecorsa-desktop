#include "fingerprint.hpp"
#include "net/room_race.hpp"
#include "sim/lap_ring.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// Races in rooms gone through again as the web version's own `MultiplayerRace` saw them
// (tools/room-race-reference.ts): each computer hears the same at the same moments, and has to show and say
// the same

namespace {

namespace net = lcd::net;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        const char* other = std::getenv("LCD_ROOM_RACE_REFERENCE");
        const std::string file =
            other != nullptr ? other : LCD_REPOSITORY "/native/tests/room_race_reference.json";
        std::ifstream in(file, std::ios::binary);
        REQUIRE_MESSAGE(in, file);
        return Json::parse(in);
    }();
    return all;
}

std::optional<double> maybe(const Json& at) {
    return at.is_null() ? std::nullopt : std::optional(at.get<double>());
}
std::optional<double> maybe(const Json& in, const char* name) {
    return in.contains(name) ? maybe(in.at(name)) : std::nullopt;
}

net::RaceStart startOf(const Json& from) {
    net::RaceStart out;
    out.id = from.at("id");
    out.lightsAt = from.at("lightsStartHostMs");
    out.hold = from.at("holdMs");
    out.laps = from.at("laps");
    if (from.contains("raceMinutes"))
        out.raceMinutes = from.at("raceMinutes").get<int>();
    const std::string mode = from.at("collisions");
    out.collisions = mode == "on"           ? net::Collisions::On
                     : mode == "off"        ? net::Collisions::Off
                     : mode == "ghost_lap1" ? net::Collisions::GhostFirstLap
                                            : net::Collisions::Protected;
    out.track = from.at("trackId");
    out.grid = from.at("grid").get<std::vector<std::string>>();
    if (from.contains("startType"))
        out.start = net::StartKind::Rolling;
    if (from.contains("qualifying"))
        for (auto& times = out.qualifying.emplace(); const Json& time : from.at("qualifying"))
            times.push_back({.peer = time.at("peer"), .lap = maybe(time.at("ms"))});
    if (from.contains("rules")) {
        const Json& rules = from.at("rules");
        out.rules = net::RoomRules{.preset = rules.at("preset"),
                                   .trackLimits = false,
                                   .penalties = rules.at("penalties"),
                                   .damage = "off",
                                   .stewards = rules.at("stewards"),
                                   .racingLine = std::nullopt,
                                   .pitStops = rules.value("pitStops", 0)};
    }
    if (from.contains("ghostedPeers"))
        out.ghosted = from.at("ghostedPeers").get<std::vector<std::string>>();
    if (from.contains("probationPeers"))
        out.onProbation = from.at("probationPeers").get<std::vector<std::string>>();
    return out;
}

net::RoomRace::Driver driverOf(const Json& from) {
    return {.peer = from.at("peerId"),
            .name = from.at("name"),
            .code = from.at("code"),
            .colour = from.at("color")};
}

net::Finished finishOf(const Json& from) {
    return {.race = from.at("id"),
            .time = from.at("timeS"),
            .penalty = from.at("penaltyS"),
            .laps = from.at("laps"),
            .bestLap = maybe(from, "bestLapMs"),
            .disqualified = from.value("dq", false),
            .trackLimits = from.value("tl", 0)};
}

net::Result resultOf(const Json& from) {
    net::Result out;
    out.race = from.at("id");
    out.final = from.at("final");
    for (const Json& row : from.at("rows")) {
        net::ResultRow& it = out.rows.emplace_back();
        it.peer = row.at("peer");
        it.position = static_cast<int>(out.rows.size());
        it.time = maybe(row, "timeS");
        it.penalty = row.at("penaltyS");
        it.laps = row.at("laps");
        it.bestLap = maybe(row, "bestLapMs");
        it.notFinished = row.value("dnf", false);
        it.disqualified = row.value("dq", false);
        it.grid = row.at("grid");
    }
    return out;
}

net::RejoinRecord recordOf(const Json& from) {
    net::RejoinRecord out;
    out.distance = from.at("dist");
    for (const Json& lap : from.at("laps"))
        out.laps.push_back(maybe(lap));
    out.best = maybe(from, "best");
    out.penalty = from.value("pen", 0.0);
    if (from.contains("serve"))
        for (const Json& one : from.at("serve"))
            out.toServe.push_back({.call = one.at("n"), .laps = one.at("laps")});
    out.stops = from.value("stops", 0);
    return out;
}

template <class T, std::size_t N> T named(const std::array<std::string_view, N>& words, const Json& word) {
    const auto it = std::ranges::find(words, word.get<std::string>());
    REQUIRE(it != words.end());
    return static_cast<T>(it - words.begin());
}

net::Call callOf(const Json& from) {
    net::Call out{.number = from.at("n"),
                  .kind = named<net::CallKind>(net::kCallWords, from.at("kind")),
                  .reason = named<net::CallReason>(net::kReasonWords, from.at("reason")),
                  .peer = from.at("peer"),
                  .at = from.at("atS"),
                  .seconds = maybe(from, "seconds"),
                  .ghostFor = maybe(from, "ghostS"),
                  .ghostUntil = maybe(from, "ghostUntilS"),
                  .nextIn = maybe(from, "inS"),
                  .toAll = from.value("all", false)};
    if (from.contains("other"))
        out.other = from.at("other").get<std::string>();
    if (from.contains("next"))
        out.next = named<net::CallKind>(net::kCallWords, from.at("next"));
    if (from.contains("withinLaps"))
        out.withinLaps = from.at("withinLaps").get<int>();
    if (from.contains("clears"))
        out.settles = from.at("clears").get<int>();
    if (from.contains("text"))
        out.text = from.at("text").get<std::string>();
    return out;
}

net::RaceFlagKind flagNamed(const std::string& word) {
    return word == "green" ? net::RaceFlagKind::Green
           : word == "fcy" ? net::RaceFlagKind::FullCourseYellow
           : word == "vsc" ? net::RaceFlagKind::VirtualSafetyCar
           : word == "red" ? net::RaceFlagKind::Red
                           : net::RaceFlagKind::Chequered;
}

std::optional<net::RaceFlagShown> flagOf(const Json& from) {
    if (from.is_null())
        return std::nullopt;
    net::RaceFlagShown out{.race = from.at("id"),
                           .kind = flagNamed(from.at("kind")),
                           .number = from.at("n"),
                           .at = from.at("atS")};
    if (from.contains("limitKmh"))
        out.limitKmh = from.at("limitKmh").get<int>();
    if (from.contains("laps"))
        out.laps = from.at("laps").get<int>();
    out.greenAt = maybe(from, "greenAtS");
    return out;
}

std::vector<double> numbersOf(const std::optional<net::RaceFlagShown>& flag) {
    if (!flag)
        return {};
    return {static_cast<double>(flag->kind),
            static_cast<double>(flag->number),
            flag->at,
            static_cast<double>(flag->limitKmh.value_or(-1)),
            static_cast<double>(flag->laps.value_or(-1)),
            flag->greenAt.value_or(-1.0)};
}

net::DirectorOrder orderOf(const Json& from) {
    const std::string kind = from.at("kind");
    net::DirectorOrder out;
    out.kind = kind == "clear" ? net::CallKind::Cleared : named<net::CallKind>(net::kCallWords, kind);
    out.seconds = from.value("seconds", 0);
    if (from.contains("n"))
        out.number = from.at("n").get<int>();
    out.text = from.value("text", "");
    out.toAll = from.value("all", false);
    return out;
}

/// Of a car, for the host's steward: id, when sent and come, across, along, speed, km/h, brake, lap, race,
/// flags
void tellSteward(net::RoomRace& race, const Json& row, std::size_t i) {
    const auto next = [&row, &i]() -> const Json& { return row.at(i++); };
    net::CarPacket packet;
    packet.peer = next();
    packet.at = next();
    const double arrival = next();
    packet.position[0] = next();
    packet.position[2] = next();
    packet.velocity[2] = next();
    packet.speedKmh = next();
    packet.brake = next();
    packet.throttle = 0.5;
    packet.along = next();
    net::RaceProgress& said = packet.info.race.emplace();
    said.race = race.start().id;
    said.distance = next();
    const unsigned flags = next();
    packet.inPits = (flags & 1U) != 0;
    packet.offTrack = (flags & 2U) != 0;
    race.hear(packet.peer, packet, arrival);
}

/// A row of what is heard of a car, as the tool writes it
net::RemoteCar heard(const Json& row, const std::string& race) {
    net::RemoteCar out;
    std::size_t i = 0;
    const auto next = [&row, &i]() -> const Json& { return row.at(i++); };
    out.peer = next();
    out.position.x = next();
    out.along = next();
    out.speedKmh = next();
    const unsigned flags = next();
    out.hazard = (flags & 1U) != 0;
    out.inPits = (flags & 2U) != 0;
    out.offTrack = (flags & 4U) != 0;
    out.silent = (flags & 8U) != 0;
    out.faltering = (flags & 16U) != 0;
    net::RaceProgress& said = out.info.race.emplace();
    said.race = next() == 1 ? race : "another";
    said.distance = next();
    said.finish = maybe(next());
    if (const Json& laps = next(); !laps.is_null())
        said.laps = laps.get<int>();
    said.best = maybe(next());
    said.last = maybe(next());
    said.penalty = maybe(next());
    if (const Json& tyres = next(); !tyres.is_null())
        said.compound = tyres.get<std::string>();
    if (const Json& laps = next(); !laps.is_null())
        said.lapsAtTimeUp = laps.get<int>();
    said.retired = next() == 1;
    return out;
}

constexpr double kNone = -999.0;

double number(std::optional<double> value) {
    return value.value_or(kNone);
}
double yes(bool value) {
    return value ? 1.0 : 0.0;
}
double letters(const std::string& code) {
    double sum = 0.0;
    for (const char c : code)
        sum = sum * 256.0 + static_cast<unsigned char>(c);
    return sum;
}
double why(std::optional<lcd::OutReason> reason) {
    return reason ? static_cast<double>(*reason) : kNone;
}

struct Written {
    std::vector<double> numbers;

    template <class... T> void add(T... values) { (numbers.push_back(static_cast<double>(values)), ...); }
};

/// In the roster, by the tool's ids: p0, p1, ... and w0 after them
double seatOf(const std::string& peer, std::size_t racers) {
    return peer.front() == 'w' ? static_cast<double>(racers) : std::stod(peer.substr(1));
}

void write(Written& out, const lcd::RaceState& state, const std::vector<net::RoomRace::Driver>& drivers,
           double now, bool looksOn, std::size_t racers, bool controlled) {
    using Phase = lcd::RaceState::Phase;
    out.add(state.phase == Phase::Lights   ? 0
            : state.phase == Phase::Racing ? 1
                                           : 2,
            state.lights, number(state.gridFor), now, state.position, looksOn ? 0 : state.lap,
            state.laps ? static_cast<double>(*state.laps) : kNone, number(state.timeLeft));
    for (const lcd::RaceState::Qualifier& it : state.qualifiers)
        out.add(yes(it.player), number(it.lap));
    if (state.formation)
        out.add(state.formation->pace, state.formation->stage);
    for (std::size_t i = 0; i < state.order.size(); i++) {
        const lcd::RaceState::Standing& it = state.order[i];
        out.add(seatOf(drivers[it.car].peer, racers), letters(drivers[it.car].code), it.lap, it.gap,
                number(it.interval), yes(it.finished), yes(it.out), why(it.why), number(it.best),
                number(it.last), it.s, it.distance, it.penalty, yes(it.inPits), it.tyres);
    }
    out.add(-1);
    for (const auto& side : {state.splits.ahead, state.splits.behind})
        out.add(side ? side->gap : kNone, side ? number(side->grew) : kNone);
    out.add(!state.blue ? 0 : state.blue->warned ? 2 : 1);
    out.add(yes(state.earnsFlaps));
    out.add(yes(state.earnsOvertake));
    for (const lcd::RaceCall& call : state.calls) {
        using Kind = lcd::RaceCall::Kind;
        using Flag = lcd::RaceCall::Flag;
        constexpr std::uint64_t kCalled = 2'000'000;
        if (call.kind != Kind::Note && call.id > kCalled) {
            out.add(200, call.id - kCalled, call.within.value_or(0.0));
            continue;
        }
        if (call.kind == Kind::Warning) {
            out.add(300, 2, 0);
            continue;
        }
        if (call.kind != Kind::Note) {
            const bool ends = call.flag == Flag::SafetyCarEnding || call.flag == Flag::RedEnding ||
                              call.flag == Flag::FullCourseYellowEnding;
            out.add(300,
                    call.kind == Kind::Green || ends                                      ? 1
                    : call.flag == Flag::SafetyCar || call.flag == Flag::FullCourseYellow ? 0
                                                                                          : 3,
                    ends ? call.seconds : call.limit);
            continue;
        }
        out.add(call.note == lcd::RaceCall::Note::LetThrough ? lcd::RaceCall::Note::NewDriver : call.note,
                call.limit);
    }
    if (controlled) {
        const auto& flag = state.directorFlag;
        out.add(-10, flag ? static_cast<double>(flag->kind) : kNone);
        if (flag)
            out.add(number(flag->greenIn), flag->limit, flag->lap, yes(flag->tooFast));
        out.add(yes(state.safetyCar.has_value()));
        if (state.safetyCar)
            out.add(yes(state.safetyCar->ending), state.safetyCar->spare, state.safetyCar->grace,
                    state.safetyCar->speed);
        out.add(yes(state.yellow != lcd::Yellow::None), yes(state.toServe.has_value()));
        if (state.toServe)
            out.add(yes(state.toServe->stops), state.toServe->seconds, state.toServe->laps,
                    state.toServe->more);
        out.add(state.owed ? seatOf(drivers[state.owed->car].peer, racers) : kNone,
                state.owed ? state.owed->left : kNone, state.owed ? state.owed->share : kNone);
    }
    out.add(-2, yes(state.closed), yes(state.official));
    for (const lcd::RaceResult& it : state.results)
        out.add(seatOf(drivers[it.car].peer, racers), number(it.time), number(it.gap), it.lapsDown, it.laps,
                number(it.best), yes(it.out), yes(it.disqualified), why(it.why), it.penalty,
                static_cast<double>(it.grid) + 1.0);
}

void write(Written& out, const net::RoomRace::Letter& letter, std::size_t racers) {
    if (const auto* finish = std::get_if<net::Finished>(&letter)) {
        out.add(-4, finish->time, finish->penalty, finish->laps, number(finish->bestLap),
                yes(finish->disqualified), finish->trackLimits);
        return;
    }
    if (!std::holds_alternative<net::Result>(letter))
        return;
    const auto& result = std::get<net::Result>(letter);
    out.add(-5, yes(result.final));
    for (const net::ResultRow& row : result.rows)
        out.add(seatOf(row.peer, racers), number(row.time), row.penalty, row.laps, number(row.bestLap),
                yes(row.notFinished), yes(row.disqualified), row.grid);
}

std::string hashed(const std::vector<double>& numbers) {
    Fingerprint print;
    for (const double number : numbers)
        print.add(number);
    return print.text();
}

/// @returns the first moment that differs, or nothing
std::string play(const Json& game) {
    const net::RaceStart start = startOf(game.at("start"));
    const double lap = game.at("lap");
    const bool looksOn = game.at("looksOn");
    const bool late = game.at("late");
    std::vector<net::RoomRace::Driver> roster;
    for (const Json& one : game.at("roster"))
        roster.push_back(driverOf(one));
    std::vector<net::RoomRace::Driver> all;
    for (const Json& one : game.at("all"))
        all.push_back(driverOf(one));
    net::RoomRace race(start, lap, driverOf(game.at("own")), roster, looksOn);
    if (game.at("host"))
        race.keepBook({.pitLane = !game.at("pit").is_null(),
                       .exempt = game.value("exempt", std::vector<std::string>{})});
    const bool controlled = game.value("controlled", false);
    std::size_t called = 0;
    if (late)
        race.beginReturn();
    else if (!looksOn)
        race.lineUp(game.at("s"));
    if (const double roll = game.at("roll");
        roll > 0.0 || (start.start == net::StartKind::Rolling && !late && !looksOn))
        race.rollUp(roll, maybe(game.at("pit")));
    const auto project = [lap](const lcd::Vector3& place, double) { return lcd::wrap(place.x, lap); };

    std::size_t n = 0;
    for (const Json& frame : game.at("frames")) {
        const double now = frame.at(0);
        const unsigned flags = frame.at(3);
        const bool kept = (flags & 2U) != 0;
        Written out;
        const Json& events = frame.at(6);
        const auto each = [&events](auto&& take) {
            for (const Json& event : events)
                take(event.at(0).get<std::string>(), event);
        };
        each([&](const std::string& what, const Json& event) {
            if (what == "present")
                race.setPresent(event.at(1).get<std::vector<std::string>>());
            else if (what == "told")
                race.takeRecord(recordOf(event.at(1)));
            else if (what == "finish")
                race.takeFinish(event.at(1), finishOf(event.at(2)));
            else if (what == "result")
                race.take(resultOf(event.at(1)));
            else if (what == "call")
                race.takeCall(callOf(event.at(1)), event.at(2));
            else if (what == "flag")
                race.setFlag(flagOf(event.at(1)));
            else if (what == "breach")
                race.takeBreach(
                    event.at(1),
                    {.race = start.id, .flag = event.at(2).at("n"), .why = event.at(2).at("why")});
            else if (what == "direct")
                CHECK(race.direct(event.at(1), orderOf(event.at(2))) == event.at(3).get<bool>());
            else if (what == "wave") {
                const Json& order = event.at(1);
                CHECK(numbersOf(race.wave(
                          {.kind = flagNamed(order.at("kind")), .limitKmh = order.value("limitKmh", 80)})) ==
                      numbersOf(flagOf(event.at(2))));
            } else if (what == "touch")
                race.touched(event.at(1), event.at(2), event.at(3), event.at(4), event.at(3));
            else if (what == "hear")
                tellSteward(race, event, 1);
            else if (what == "record") {
                const std::optional<net::RejoinRecord> record = race.recordOf(event.at(1));
                CHECK(record.has_value() == !event.at(2).is_null());
                if (record && !event.at(2).is_null()) {
                    const net::RejoinRecord theirs = recordOf(event.at(2));
                    CHECK(record->distance == theirs.distance);
                    CHECK(record->laps == theirs.laps);
                    CHECK(record->best == theirs.best);
                    CHECK(record->penalty == theirs.penalty);
                    CHECK(record->stops == theirs.stops);
                    REQUIRE(record->toServe.size() == theirs.toServe.size());
                    for (std::size_t k = 0; k < theirs.toServe.size(); k++) {
                        CHECK(record->toServe[k].call == theirs.toServe[k].call);
                        CHECK(record->toServe[k].laps == theirs.toServe[k].laps);
                    }
                }
            }
        });
        // What came of the letters that were heard, before the picture
        race.letters();
        std::vector<net::RemoteCar> cars;
        for (const Json& row : frame.at(7))
            cars.push_back(heard(row, start.id));
        for (net::RemoteCar& car : cars) {
            const net::RoomRace::Driver& driver =
                *std::ranges::find(all, car.peer, &net::RoomRace::Driver::peer);
            car.info.code = driver.code;
            car.info.colour = driver.colour;
            car.info.name = driver.name;
        }
        std::vector<const net::RemoteCar*> seen;
        for (const net::RemoteCar& car : cars)
            seen.push_back(&car);

        std::optional<bool> goesOn;
        if (kept) {
            goesOn = race.keepBook(now, seen, project);
        } else {
            race.tick(now);
            each([&](const std::string& what, const Json& event) {
                if (what == "on")
                    race.goOn(event.at(1));
                else if (what == "box") {
                    CHECK(race.goesToPits());
                    race.putBack(event.at(1));
                } else if (what == "spoil")
                    race.spoilLap();
                else if (what == "retire")
                    race.retire(lcd::OutReason::Damage);
            });
            const double penalty = frame.at(5);
            const lcd::RaceState& state = race.drive({.s = frame.at(1),
                                                      .speed = frame.at(2),
                                                      .inPits = (flags & 1U) != 0,
                                                      .tyres = static_cast<lcd::CompoundSlot>(frame.at(4)),
                                                      .penalty = penalty,
                                                      .disqualified = penalty > 25.0,
                                                      .strikes = static_cast<int>(penalty / 5.0)});
            write(out, state, race.drivers(), race.clock().now, looksOn, start.grid.size(), controlled);
        }
        const net::RaceProgress said = race.progress();
        if (!kept) {
            out.add(-3, said.distance, number(said.finish), said.laps ? *said.laps : kNone, number(said.best),
                    number(said.last), number(said.penalty), said.lapsAtTimeUp ? *said.lapsAtTimeUp : kNone,
                    yes(said.retired));
            race.see(seen, project);
            if (frame.size() > 9)
                tellSteward(race, frame.at(9), 0);
            if (controlled) {
                race.judge(now);
                race.watchFlags(std::max(30.0, frame.at(2).get<double>()) * 3.6, 0.0, {});
            }
            for (const net::RemoteCar& car : cars)
                out.add(yes(race.opensTo(car.peer)));
        }
        for (const net::RoomRace::Letter& letter : race.letters())
            write(out, letter, start.grid.size());
        if (controlled) {
            const std::vector<net::Call> calls = race.calls().all();
            const auto seat = [](const std::string& peer) {
                return peer.front() == 'w' ? 100.0 : std::stod(peer.substr(1));
            };
            if (calls.size() != std::exchange(called, calls.size()))
                for (const net::Call& it : calls)
                    out.add(-7, it.number, it.kind, it.reason, seat(it.peer), it.at,
                            it.other ? seat(*it.other) : kNone, number(it.seconds), number(it.ghostFor),
                            number(it.ghostUntil), it.next ? static_cast<double>(*it.next) : kNone,
                            number(it.nextIn), it.withinLaps ? *it.withinLaps : kNone,
                            it.settles ? *it.settles : kNone, it.text.value_or("").size(), yes(it.toAll));
            std::vector<net::RoomRace::Owes> owed = race.toServe();
            std::ranges::sort(owed, {}, [](const net::RoomRace::Owes& it) { return it.call.number; });
            for (const net::RoomRace::Owes& it : owed)
                out.add(-8, it.call.number, seat(it.call.peer), yes(it.call.kind == net::CallKind::StopGo),
                        it.call.seconds.value_or(0.0), it.laps ? *it.laps : kNone);
        }
        if (goesOn)
            out.add(-6, yes(*goesOn));

        const Json& theirs = frame.at(8);
        if (theirs.is_array()) {
            const auto web = theirs.get<std::vector<double>>();
            if (web != out.numbers) {
                std::size_t i = 0;
                while (i < web.size() && i < out.numbers.size() && web[i] == out.numbers[i])
                    i++;
                const auto around = [i](const std::vector<double>& of) {
                    std::string text;
                    for (std::size_t k = i > 12 ? i - 12 : 0; k < std::min(of.size(), i + 14); k++)
                        text += (k == i ? "  >> " : " ") + Json(of[k]).dump();
                    return text;
                };
                return " moment " + std::to_string(n) + ", number " + std::to_string(i) + "\n theirs" +
                       around(web) + "\n ours  " + around(out.numbers);
            }
        } else if (theirs.get<std::string>() != hashed(out.numbers)) {
            return " moment " + std::to_string(n);
        }
        n++;
    }
    return {};
}

} // namespace

TEST_CASE("room race: as the web version's own went") {
    const Json& games = reference();
    REQUIRE_FALSE(games.empty());
    int wrong = 0;
    for (const Json& game : games) {
        const std::string found = play(game);
        CHECK_MESSAGE(found.empty(), "race ", game.at("race").get<int>(), " as ",
                      game.at("me").get<std::string>(), game.at("late").get<bool>() ? " (late): " : ": ",
                      found);
        if (!found.empty() && ++wrong > 4)
            break;
    }
}

namespace {

/// This player and another, over two laps of 1000 m
struct Two {
    explicit Two(bool hosts = false, net::RaceStart start = started()) : race(start, 1000.0, me(), roster()) {
        race.setPresent({"me", "it"});
        if (hosts)
            race.keepBook({.pitLane = false});
        race.lineUp(990.0);
    }
    static net::RaceStart started() {
        net::RaceStart out;
        out.id = "race1";
        out.lightsAt = 10'000.0;
        out.laps = 2;
        out.track = "test_pad";
        out.grid = {"me", "it"};
        return out;
    }
    static net::RoomRace::Driver me() { return {"me", "Ann Lee", "LEE", "#112233"}; }
    static std::vector<net::RoomRace::Driver> roster() { return {me(), {"it", "Bob Lee", "LEE", "#445566"}}; }

    /// Seconds after the start
    const lcd::RaceState& at(double now, double s, double theirs = -20.0, bool danger = false) {
        race.tick(race.startsAt() + now * 1000.0);
        net::RemoteCar car;
        car.peer = "it";
        car.along = lcd::wrap(theirs, 1000.0);
        car.info.vehicle = "lc26";
        car.info.colour = "#445566";
        car.hazard = danger;
        net::RaceProgress& said = car.info.race.emplace();
        said.race = "race1";
        said.distance = theirs;
        const net::RemoteCar* const seen = &car;
        race.see(std::span(&seen, 1), [](const lcd::Vector3&, double near) { return near; });
        own.s = lcd::wrap(s, 1000.0);
        own.speed = 40.0;
        return race.drive(own);
    }
    /// Round the lap from one place to another, in pieces
    void go(double from, double to, double& now, double theirs = -20.0) {
        for (double s = from; s < to; s += 40.0)
            at(now += 1.0, s, theirs);
        at(now += 1.0, to, theirs);
    }

    net::RoomRace race;
    net::RoomRace::Own own;
};

} // namespace

TEST_CASE("room race: what is shown of this player and the others") {
    Two two;
    two.own.stops = 2;
    const lcd::RaceState& state = two.at(3.0, 995.0);
    CHECK(state.online);
    CHECK(state.now == 3.0);
    CHECK_FALSE(state.official);
    const auto me = std::ranges::find_if(state.order, &lcd::RaceState::Standing::player);
    REQUIRE(me != state.order.end());
    CHECK(me->car == 0);
    CHECK(me->stops == 2);
    // Two of one name
    const auto drivers = two.race.drivers();
    REQUIRE(drivers.size() == 2);
    CHECK(drivers[0].peer == "me");
    CHECK(drivers[0].code != drivers[1].code);
    CHECK(drivers[1].name == "Bob Lee");
    CHECK(drivers[1].colour == "#445566");
}

TEST_CASE("room race: a few of the newest things are said, each for a while") {
    Two two;
    two.at(20.0, 995.0);
    for (int i = 1; i <= 9; i++)
        two.race.say({.kind = lcd::RaceCall::Kind::Penalty, .seconds = 1.0 * i});
    const std::vector<lcd::RaceCall> first = two.at(20.1, 996.0).calls;
    REQUIRE_FALSE(first.empty());
    CHECK(first.size() < 9);
    CHECK(first[0].seconds == 9.0);
    CHECK(first[0].at == 20.0);
    CHECK(first[1].seconds == 8.0);
    CHECK(first[0].id != first[1].id);
    CHECK(two.at(60.0, 997.0).calls.empty());
}

TEST_CASE("room race: a finish is told until the host has heard of it") {
    Two two;
    double now = 0.0;
    two.go(990.0, 3010.0, now);
    REQUIRE(two.race.hasFinished());
    // Before anything official, as this computer sees it
    const lcd::RaceState& state = two.race.state();
    CHECK_FALSE(state.official);
    CHECK_FALSE(state.closed);
    REQUIRE(state.results.size() == 2);
    CHECK(state.results[0].player);
    int told = 0;
    net::Finished finish;
    for (int i = 0; i < 90; i++) {
        for (const net::RoomRace::Letter& letter : two.race.letters())
            if (const auto* it = std::get_if<net::Finished>(&letter)) {
                told++;
                finish = *it;
            }
        two.at(now += 0.5, 3015.0);
    }
    CHECK(told == 6);
    CHECK(finish.laps == 2);

    Two heard;
    now = 0.0;
    heard.go(990.0, 3010.0, now);
    CHECK(heard.race.letters().size() == 1);
    net::Result result;
    result.race = "race1";
    result.rows.push_back({.peer = "me", .position = 1, .time = 80.0, .laps = 2});
    result.rows.push_back({.peer = "it", .position = 2, .notFinished = true, .grid = 2});
    heard.race.take(result);
    for (int i = 0; i < 20; i++)
        heard.at(now += 1.0, 3015.0);
    CHECK(heard.race.letters().empty());
    CHECK(heard.race.state().official);
}

TEST_CASE("room race: a host tells the result again to who hasn't heard it") {
    Two host(true);
    double now = 0.0;
    host.at(now += 1.0, 990.0, 5.0);
    host.go(990.0, 3010.0, now, 1900.0);
    const net::Finished theirs{.race = "race1", .time = now, .laps = 2};
    host.at(now += 1.0, 3015.0, 2001.0);
    host.race.letters();
    host.race.takeFinish("it", theirs);
    const auto count = [&] {
        int results = 0;
        for (const net::RoomRace::Letter& letter : host.race.letters())
            results += std::holds_alternative<net::Result>(letter) ? 1 : 0;
        return results;
    };
    CHECK(count() == 1);
    CHECK(count() == 0);
    host.race.takeFinish("it", theirs);
    CHECK(count() == 1);
    host.race.takeFinish("it", {.race = "race1", .time = 1.0});
    CHECK(count() == 1);
    host.at(now += 1.0, 3020.0, 2010.0);
    CHECK(host.race.state().closed);
}

TEST_CASE("room race: a rolling start without its pole car") {
    net::RaceStart start = Two::started();
    start.start = net::StartKind::Rolling;
    // Somebody nobody knows is in front
    start.grid = {"gone", "me", "it"};
    net::RoomRace race(start, 1000.0, Two::me(), Two::roster());
    race.setPresent({"me", "it"});
    race.lineUp(700.0);
    race.rollUp(20.0, std::nullopt);
    race.tick(race.startsAt() + 500.0);
    const lcd::RaceState& state = race.drive({.s = 710.0, .speed = 20.0});
    REQUIRE(state.formation);
    CHECK(state.formation->toLine == doctest::Approx(290.0));
}

TEST_CASE("room race: a car is given other numbers everywhere") {
    lcd::RaceState race;
    race.order = {{.car = 0, .player = true}, {.car = 1}, {.car = 7}};
    race.qualifiers = {{.car = 1}};
    race.results = {{.car = 1}, {.car = 0}};
    race.calls = {{.kind = lcd::RaceCall::Kind::Warning, .car = 0, .other = 1}, {.car = 1}};
    race.splits.ahead = {.car = 1};
    race.splits.behind = {.car = 0};
    race.blue = {.car = 1};
    const std::vector<std::size_t> numbers{63, 4};
    const lcd::RaceState now = net::renumbered(race, numbers);
    CHECK(now.order[0].car == 63);
    CHECK(now.order[1].car == 4);
    CHECK(now.order[2].car == 7);
    CHECK(now.qualifiers[0].car == 4);
    CHECK(now.results[0].car == 4);
    CHECK(now.results[1].car == 63);
    CHECK(now.calls[0].car == 63);
    CHECK(now.calls[0].other == 4);
    CHECK(now.calls[1].car == 4);
    CHECK_FALSE(now.calls[1].other);
    CHECK(now.splits.ahead->car == 4);
    CHECK(now.splits.behind->car == 63);
    CHECK(now.blue->car == 4);
}

TEST_CASE("room race: a race over a time waits for a whole lap more") {
    net::RaceStart start = Two::started();
    start.raceMinutes = 5;
    const auto closes = [&](std::optional<double> best, int laps, double time) {
        net::ResultBook book(start);
        CHECK_FALSE(book.closesAt());
        book.add("me", {.race = "race1", .time = time, .laps = laps, .bestLap = best}, 1000.0);
        return *book.closesAt() - 1000.0;
    };
    CHECK(closes(100'000.0, 3, 330.0) == 150'000.0);
    CHECK(closes({}, 3, 330.0) == 165'000.0);
    CHECK(closes(20'000.0, 15, 330.0) == 90'000.0);
    CHECK(closes({}, 0, 330.0) == 90'000.0);
}

TEST_CASE("a lap clock goes on where a race was left") {
    lcd::LapClock laps(1000.0);
    laps.start(990.0);
    laps.resume(100.0, 3100.0, 200.0, {60'000.0, std::nullopt, 50'000.0}, 50'000.0);
    CHECK(laps.laps() == 3);
    CHECK(laps.distance() == 3100.0);
    CHECK(laps.last() == 50'000.0);
    CHECK(laps.best() == 50'000.0);
    // The one that nobody timed counts as long as the others
    CHECK(laps.lapsBy(59.9) == 0);
    CHECK(laps.lapsBy(60.1) == 1);
    CHECK(laps.lapsBy(114.9) == 1);
    CHECK(laps.lapsBy(115.1) == 2);
    CHECK(laps.lapsBy(164.9) == 2);
    CHECK(laps.lapsBy(165.1) == 3);
    CHECK_FALSE(laps.finishAfter(4));
    CHECK(laps.finishAfter(3));
    CHECK(laps.finishedAt() == 165.0);
    CHECK(laps.finishLaps() == 3);
    CHECK_FALSE(laps.finishAfter(3));

    // Never later than now, and a lap that is too short is no lap
    lcd::LapClock early(1000.0);
    early.resume(100.0, 2100.0, 80.0, {60'000.0, 1.0}, {});
    CHECK(early.last() == 60'000.0);
    CHECK_FALSE(early.best());
    lcd::LapClock none(1000.0);
    none.resume(900.0, -100.0, 5.0, {}, {});
    CHECK(none.laps() == 0);
}

TEST_CASE("another car's laps are put down from what it says") {
    using Laps = std::vector<std::optional<double>>;
    net::LapLog log;
    // Its first word: two laps nobody here saw
    log.note(2, 61'000.4, 130.0);
    CHECK(log.laps(3) == Laps{{}, {}, {}});
    // The count comes before the time
    log.note(3, 61'000.0, 190.0);
    CHECK(log.laps(3) == Laps{{}, {}, {}});
    log.note(3, 59'500.4, 190.2);
    CHECK(log.laps(3) == Laps{{}, {}, 59'500.0});
    // Two at once: the first of them is not known
    log.note(5, 59'500.0, 310.0);
    log.note(5, 58'000.0, 310.1);
    CHECK(log.laps(5) == Laps{{}, {}, 59'500.0, {}, 58'000.0});
    // The very same time again
    log.note(6, 58'000.0, 370.0);
    log.note(6, 58'000.0, 380.0);
    log.note(7, 57'000.0, 430.0);
    CHECK(log.laps(7) == Laps{{}, {}, 59'500.0, {}, 58'000.0, 58'000.0, 57'000.0});
}

TEST_CASE("room race: a car is where it is drawn, but for leaps and after its finish") {
    net::RemoteCar car;
    car.along = 990.0;
    car.info.race.emplace().distance = 1990.0;
    CHECK(net::raceDistance(car, 15.0, 1000.0) == doctest::Approx(2015.0));
    CHECK(net::raceDistance(car, 980.0, 1000.0) == doctest::Approx(1980.0));
    CHECK(net::raceDistance(car, 400.0, 1000.0) == 1990.0);
    CHECK(net::raceDistance(car, std::nan(""), 1000.0) == 1990.0);
    car.info.race->finish = 90.0;
    CHECK(net::raceDistance(car, 15.0, 1000.0) == 1990.0);
}
