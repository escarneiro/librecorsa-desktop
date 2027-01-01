#include "content/track_file.hpp"
#include "made_up_wire.hpp"
#include "net/computer_cars.hpp"
#include "net/race_desk.hpp"
#include "sim/lap_ring.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <variant>
#include <vector>

/// Whole races in a room of several computers, each with a clock of its own, that hear each other a little
/// late. The cars only roll round: what counts is what the computers make of it
namespace {

namespace net = lcd::net;
using lcd::RaceState;
using Phase = RaceState::Phase;

const lcd::Track& pad() {
    static const lcd::Track made{lcd::loadTrack(std::filesystem::path(LCD_REPOSITORY) /
                                                "test-content/tracks/test_pad/track_data.json")};
    return made;
}
constexpr double kPicture = 1000.0 / 60.0;
/// ms
constexpr double kWay = 40.0;

struct Computer {
    Computer(int place, double ahead)
        : number(place), clock(ahead), peer("peer_" + std::to_string(place)),
          token("0123456789a" + std::to_string(place)) {
        connect();
    }

    void connect() {
        state = {};
        own.reset();
        desk.reset();
        room.reset();
        connection.reset();
        wire = std::make_unique<lcd::test::MadeUpWire>();
        connection = std::make_unique<net::RoomConnection>(*wire, net::RoomConnection::Tokens{"h", token},
                                                           "wss://a/api", [] { return 0.5; });
        room = std::make_unique<net::Room>(*wire, *connection, peer, 9,
                                           [this] { return std::uniform_real_distribution(0.0, 1.0)(dice); });
        desk = std::make_unique<net::RaceDesk>(*room);
        room->setDriver({"Driver " + std::to_string(number), "DR" + std::to_string(number), "#112233"},
                        "lc26", "test_pad", {});
        desk->setRoad(&pad(), "test_pad");
    }

    double now(double time) const { return time + clock; }

    /// One picture
    void frame(double time) {
        const double here = now(time);
        room->hear(here);
        for (const net::RoomNews& one : room->news()) {
            desk->take(one);
            if (const auto* result = std::get_if<net::said::ResultCame>(&one))
                official = result->result;
        }
        for (const net::RaceDesk::Order& order : desk->orders()) {
            if (const auto* begins = std::get_if<net::RaceDesk::Begins>(&order)) {
                begun.push_back(*begins);
                computers.assign(desk->computers().size(), {});
                for (std::size_t i = 0; i < computers.size(); i++)
                    computers[i].distance =
                        -10.0 - 8.0 * static_cast<double>(begins->computers->places.at(i));
                own.emplace(lcd::OwnRace::Start{.run = begins->run,
                                                .slot = begins->slot,
                                                .cars = begins->cars,
                                                .rolling = begins->rolling,
                                                .penalties = begins->rules.penalties,
                                                .limits = {},
                                                .backAt = begins->backAt});
                state = {};
                state.place.s =
                    begins->backAt.value_or(pad().length() - 10.0 - 8.0 * static_cast<double>(begins->slot));
            } else if (std::holds_alternative<net::RaceDesk::Qualifies>(order)) {
                qualifies++;
                state = {};
            } else if (std::holds_alternative<net::RaceDesk::ToPits>(order)) {
                toPits++;
            } else {
                left++;
                own.reset();
            }
        }
        const double moment = here / 1000.0;
        if (own) {
            const auto seconds = [](std::optional<double> ms) {
                return ms ? std::optional(*ms / 1000.0) : std::nullopt;
            };
            own->set({.lights = seconds(desk->lightsAt()),
                      .starts = seconds(desk->startsAt()),
                      .race = desk->state(),
                      .over = desk->race()->hasFinished(),
                      .out = desk->race()->hasRetired()});
            own->step(moment);
            if (own->started() && startedAt == 0.0)
                startedAt = time;
            state.ownRace = own->reading({}, 0.0, false);
        }
        const bool drives = (!own || own->started()) && !stands;
        state.place.forwards = drives ? speed : 0.0;
        state.place.s = lcd::wrap(state.place.s + state.place.forwards * kPicture / 1000.0, pad().length());
        const net::RaceDesk::Own mine{.car = state, .autopilot = false};
        desk->follow(here, &mine);

        net::CarPacket packet;
        packet.position = {state.place.s, 0.0, 0.0};
        packet.along = state.place.s;
        packet.speedKmh = state.place.forwards * 3.6;
        const lcd::TrackSample at = pad().sampleAt(state.place.s);
        packet.position = {at.position.x, at.position.y, at.position.z};
        packet.velocity = {at.tangent.x * state.place.forwards, 0.0, at.tangent.z * state.place.forwards};
        const double half = 0.5 * std::atan2(at.tangent.x, at.tangent.z);
        packet.turn = {0.0, std::sin(half), 0.0, std::cos(half)};
        packet.info.code = "DR" + std::to_string(number);
        packet.info.vehicle = "lc26";
        packet.info.track = "test_pad";
        packet.info.race = desk->progress(state);
        std::vector<net::CarPacket> theirs;
        for (std::size_t i = 0; i < computers.size() && i < desk->computers().size(); i++)
            if (auto of = computer(i))
                theirs.push_back(*of);
        std::vector<const net::RemoteCar*> cars =
            room->frame(here, desk->hidden() ? nullptr : &packet, theirs);
        std::vector<net::RemoteCar> run;
        for (const net::CarPacket& car : theirs)
            run.push_back(net::seenAs(car));
        for (const net::RemoteCar& car : run)
            cars.push_back(&car);
        desk->see(cars, desk->hidden() ? nullptr : &packet);
        desk->report(computers);
    }

    /// One of the computer's drivers goes on, each a little slower than the one before it
    std::optional<net::CarPacket> computer(std::size_t i) {
        lcd::RoomComputers::Reading& is = computers[i];
        if (is.removed)
            return std::nullopt;
        const double pace = is.out || !own->started() ? 0.0 : 68.0 - 3.0 * static_cast<double>(i);
        is.distance += pace * kPicture / 1000.0;
        const double goal = pad().length() * desk->race()->start().laps;
        if (is.distance >= goal && !is.finishedAt) {
            is.finishedAt = desk->race()->clock().now - (is.distance - goal) / pace;
            is.finishLaps = desk->race()->start().laps;
            is.best = 40'000.0 + static_cast<double>(i);
        }
        lcd::DriveState car;
        car.place.s = lcd::wrap(is.distance, pad().length());
        car.place.forwards = pace;
        lcd::CarPose pose;
        pose.position = pad().sampleAt(car.place.s).position;
        return net::packetOf(
            {.driver = desk->computers()[i], .place = i, .car = car, .pose = pose, .race = is}, "test_pad",
            desk->race()->start().id);
    }

    const RaceState& race() const {
        REQUIRE(desk->state() != nullptr);
        return *desk->state();
    }

    int number;
    double clock;
    std::mt19937 dice{1};
    std::string peer;
    std::string token;
    std::unique_ptr<lcd::test::MadeUpWire> wire;
    std::unique_ptr<net::RoomConnection> connection;
    std::unique_ptr<net::Room> room;
    std::unique_ptr<net::RaceDesk> desk;

    double speed = 0.0;
    bool stands = false;
    bool dead = false;
    lcd::DriveState state;
    std::vector<lcd::RoomComputers::Reading> computers;
    std::optional<lcd::OwnRace> own;
    double startedAt = 0.0;
    std::vector<net::RaceDesk::Begins> begun;
    int qualifies = 0;
    int left = 0;
    int toPits = 0;
    std::optional<net::Result> official;
};

struct Party {
    explicit Party(int players) {
        for (int i = 0; i < players; i++) {
            all.push_back(std::make_unique<Computer>(i, 5000.0 + 777.0 * i));
            all.back()->speed = 70.0 - 4.0 * i;
        }
        Computer& host = *all[0];
        host.room->host("ABC", "");
        host.wire->server(R"({"t":"welcome","iceServers":[]})");
        for (int i = 1; i < players; i++)
            join(*all[static_cast<std::size_t>(i)]);
        go(2.0);
        REQUIRE(host.room->lobby()->players.size() == static_cast<std::size_t>(players));
    }

    void join(Computer& guest) {
        Computer& host = *all[0];
        guest.room->join("ABC", "");
        guest.wire->server(R"({"t":"welcome","iceServers":[]})");
        guest.room->hear(guest.now(time));
        guest.wire->server(R"({"t":"signal","data":{"sdp":{"type":"answer","sdp":"x"}}})");
        guest.wire->link("room_host");
        host.wire->server(R"({"t":"signal","from":")" + guest.token +
                          R"(","data":{"sdp":{"type":"offer","sdp":"x"}}})");
        host.wire->link("room_guest_" + guest.token);
        guest.room->hear(guest.now(time));
        host.room->hear(host.now(time));
    }

    void deliver(Computer& from) {
        Computer& host = *all[0];
        const auto reaches = [&](const std::string& link) -> std::pair<Computer*, std::string> {
            if (&from != &host)
                return {&host, "room_guest_" + from.token};
            for (const auto& one : all)
                if (link == "room_guest_" + one->token)
                    return {one.get(), "room_host"};
            return {nullptr, {}};
        };
        for (const auto& [link, text] : std::exchange(from.wire->messages, {}))
            if (const auto [to, by] = reaches(link); to != nullptr)
                mail.push_back({time + kWay, to, net::wire::PeerText{by, text}});
        for (const auto& [link, bytes] : std::exchange(from.wire->cars, {}))
            if (const auto [to, by] = reaches(link); to != nullptr)
                mail.push_back({time + kWay, to, net::wire::PeerBytes{by, bytes}});
    }

    void go(double seconds, const std::function<void()>& look = {}) {
        for (const double end = time + seconds * 1000.0; time < end;) {
            time += kPicture;
            std::erase_if(mail, [this](Letter& letter) {
                if (letter.at > time)
                    return false;
                if (overheard)
                    overheard(*letter.to, letter.event);
                if (!letter.to->dead)
                    letter.to->wire->say(std::move(letter.event));
                return true;
            });
            for (const auto& one : all)
                if (!one->dead) {
                    one->frame(time);
                    deliver(*one);
                }
            if (look)
                look();
        }
    }

    /// Until everybody's result is final, or this long
    void finish(double seconds) {
        for (int i = 0; i < static_cast<int>(seconds); i++) {
            go(1.0);
            if (std::ranges::all_of(all, [](const auto& one) {
                    return one->dead || (one->desk->state() != nullptr && one->desk->state()->closed &&
                                         one->desk->state()->official);
                }))
                return;
        }
    }

    Computer& operator[](std::size_t i) { return *all[i]; }

    struct Letter {
        double at;
        Computer* to;
        net::WireEvent event;
    };
    std::vector<std::unique_ptr<Computer>> all;
    std::vector<Letter> mail;
    /// Hears all that comes for anybody
    std::function<void(Computer& to, const net::WireEvent& event)> overheard;
    double time = 0.0;
};

net::RoomSettings settingsFor(int laps) {
    net::RoomSettings out;
    out.track = "test_pad";
    out.laps = laps;
    return out;
}

/// Makes what somebody might send who means harm, or whose line does it
struct Spoiler {
    std::size_t below(std::size_t n) { return n == 0 ? 0 : dice() % n; }

    /// Where a number, a word or a list begins, and how long it is
    static std::pair<std::size_t, std::size_t> valueFrom(const std::string& text, std::size_t at) {
        at = text.find(':', at);
        if (at == std::string::npos)
            return {text.size(), 0};
        at++;
        if (at < text.size() && text[at] == '"') {
            const std::size_t end = text.find('"', at + 1);
            return {at, end == std::string::npos ? text.size() - at : end - at + 1};
        }
        return {at, std::min(text.find_first_of(",}]", at), text.size()) - at};
    }

    std::string spoilt(std::string text, const std::string& other) {
        static const std::array<std::string, 24> kValues{"0",
                                                         "-1",
                                                         "1e999",
                                                         "-1e308",
                                                         "1e-320",
                                                         "9007199254740993",
                                                         "2147483648",
                                                         "-2147483649",
                                                         "0.5",
                                                         "64",
                                                         "1000000",
                                                         "null",
                                                         "true",
                                                         "false",
                                                         "[]",
                                                         "{}",
                                                         "[[[[]]]]",
                                                         "\"\"",
                                                         "\"peer_1\"",
                                                         "\"bot_1\"",
                                                         "\"\\ud800\"",
                                                         "\"\\u0000x\"",
                                                         "\"toString\"",
                                                         "{\"peer\":\"peer_0\"}"};
        for (std::size_t n = 1 + below(3); n > 0; n--) {
            if (text.empty())
                return text;
            const std::size_t at = below(text.size());
            switch (below(8)) {
            case 0:
                text[at] = static_cast<char>(below(256));
                break;
            case 1:
                text.erase(at, 1 + below(20));
                break;
            case 2:
                text.insert(at, text.substr(below(text.size()), below(200)));
                break;
            case 3:
                text = text.substr(0, at) + other.substr(below(other.size()));
                break;
            default: {
                const auto [from, size] = valueFrom(text, at);
                if (size > 0)
                    text.replace(from, size, kValues[below(kValues.size())]);
            }
            }
        }
        return text;
    }

    std::vector<std::uint8_t> spoilt(std::vector<std::uint8_t> bytes, const std::vector<std::uint8_t>& other) {
        static constexpr std::array<double, 10> kValues{
            std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(), 0.0, -1.0, 1e300, -1e300, 1e-310, 4294967296.0, 1e9};
        for (std::size_t n = 1 + below(3); n > 0; n--) {
            if (bytes.empty())
                return bytes;
            const std::size_t at = below(bytes.size());
            const double value = kValues[below(kValues.size())];
            switch (below(7)) {
            case 0:
                bytes.resize(at);
                break;
            case 1:
                bytes.insert(bytes.end(), other.begin() + static_cast<std::ptrdiff_t>(below(other.size())),
                             other.end());
                break;
            case 2:
                if (at + sizeof value <= bytes.size())
                    std::memcpy(bytes.data() + at, &value, sizeof value);
                break;
            case 3: {
                const float small = static_cast<float>(value);
                if (at + sizeof small <= bytes.size())
                    std::memcpy(bytes.data() + at, &small, sizeof small);
                break;
            }
            default:
                bytes[at] = static_cast<std::uint8_t>(below(3) == 0 ? 255 : below(256));
            }
        }
        return bytes;
    }

    std::mt19937 dice;
};

/// "0 1 2": who came where, by their computers' numbers
std::string places(const Computer& at) {
    std::string out;
    const std::vector<net::RoomRace::Driver> drivers = at.desk->race()->drivers();
    for (const lcd::RaceResult& result : at.race().results)
        out += drivers[result.car].peer.back();
    return out;
}

} // namespace

TEST_CASE("race desk: everybody starts at once and comes to the same result") {
    Party party(3);
    party[0].room->settle(settingsFor(2));
    // The quickest comes last
    party[0].speed = 60.0;
    party[2].speed = 72.0;
    party[0].room->start();
    party.go(6.0);
    for (std::size_t i = 0; i < 3; i++) {
        REQUIRE(party[i].begun.size() == 1);
        CHECK(party[i].begun[0].slot == i);
        CHECK(party[i].begun[0].cars == 3);
        CHECK_FALSE(party[i].begun[0].computers);
        CHECK(party[i].race().phase == Phase::Lights);
        CHECK(party[i].race().gridFor.value_or(0.0) > 20.0);
        CHECK(party[i].desk->heldOnGrid());
    }
    party.finish(300.0);
    CHECK(std::abs(party[1].startedAt - party[0].startedAt) < 25.0);
    CHECK(std::abs(party[2].startedAt - party[0].startedAt) < 25.0);
    for (std::size_t i = 0; i < 3; i++) {
        CHECK(party[i].race().phase == Phase::Finished);
        CHECK(party[i].race().closed);
        CHECK(party[i].race().official);
        CHECK(places(party[i]) == "210");
        CHECK(party[i].desk->race()->drivers()[0].code == "DR" + std::to_string(i));
        CHECK(party[i].desk->race()->drivers()[0].name == "Driver " + std::to_string(i));
        CHECK(std::ranges::all_of(party[i].race().results,
                                  [](const lcd::RaceResult& it) { return it.best.has_value(); }));
        for (std::size_t k = 0; k < 3; k++) {
            CHECK(party[i].race().results[k].time == party[0].race().results[k].time);
            CHECK(party[i].race().results[k].best == party[0].race().results[k].best);
        }
    }
    CHECK(party[0].race().position == 3);
    CHECK(party[2].race().position == 1);
    // Out of the race, together
    party[0].desk->leave();
    party.go(1.0);
    for (std::size_t i = 0; i < 3; i++) {
        CHECK(party[i].left == 1);
        CHECK(party[i].desk->race() == nullptr);
    }
}

TEST_CASE("race desk: a driver whose program had ended is back where they were") {
    Party party(3);
    party[0].room->settle(settingsFor(3));
    party[0].room->start();
    party.go(6.0);
    // Until everybody is on the second lap
    while (party[2].race().order.back().distance < 1.2 * pad().length() && party.time < 300'000.0)
        party.go(1.0);
    const double had = party[1].desk->race()->progress().distance;
    party[1].dead = true;
    party[0].wire->state("room_guest_" + party[1].token, net::wire::LinkState::State::Failed);
    party.go(4.0);
    party[1].dead = false;
    party[1].begun.clear();
    party[1].official.reset();
    party[1].connect();
    party.join(party[1]);
    party.go(3.0);
    REQUIRE(party[1].begun.size() == 1);
    REQUIRE(party[1].begun[0].backAt);
    CHECK_FALSE(party[1].desk->race()->isReturning());
    const RaceState& back = party[1].race();
    REQUIRE(back.position > 0);
    const RaceState::Standing& me = back.order[back.position - 1];
    CHECK(me.distance > had - 5.0);
    CHECK(me.distance < had + 3.5 * 70.0);
    CHECK(me.lap == 2);
    CHECK(std::ranges::any_of(back.calls, [](const lcd::RaceCall& call) {
        return call.note == lcd::RaceCall::Note::Back && call.limit == 2.0;
    }));
    party.finish(300.0);
    for (std::size_t i = 0; i < 3; i++) {
        CHECK(places(party[i]) == "012");
        CHECK(party[i].race().results[1].laps == 3);
    }
}

TEST_CASE("race desk: a host who has finished leaves the race to the others") {
    Party party(3);
    party[0].room->settle(settingsFor(2));
    party[1].speed = 45.0;
    party[2].speed = 40.0;
    party[0].room->start();
    party.go(6.0);
    for (int i = 0; i < 200 && !party[0].desk->race()->hasFinished(); i++)
        party.go(1.0);
    party.go(1.0);
    party[0].desk->leave();
    CHECK(party[0].desk->race() == nullptr);
    CHECK(party[0].room->race());
    party.go(1.0);
    CHECK(party[0].left == 1);
    REQUIRE(party[1].desk->race() != nullptr);
    for (int i = 0; i < 100 && !(party[1].official && party[1].official->final); i++)
        party.go(1.0);
    REQUIRE(party[2].official);
    CHECK(party[2].official->final);
    REQUIRE(party[2].official->rows.size() == 3);
    CHECK(party[2].official->rows[0].peer == "peer_0");
    CHECK(party[2].official->rows[2].peer == "peer_2");
    CHECK(party[2].official->rows[2].time);
}

TEST_CASE("race desk: before that the race ends for all, and a guest leaves alone") {
    Party party(3);
    party[0].room->settle(settingsFor(2));
    party[0].room->start();
    party.go(40.0);
    REQUIRE(party[2].desk->drives());
    party[2].desk->leave();
    party.go(2.0);
    CHECK(party[2].left == 1);
    CHECK(party[2].desk->race() == nullptr);
    CHECK(party[2].begun.size() == 1);
    CHECK(party[1].desk->drives());
    party[0].desk->leave();
    party.go(1.0);
    CHECK(party[1].desk->race() == nullptr);
    CHECK(party[1].left == 1);
    CHECK_FALSE(party[0].room->race());
}

TEST_CASE("race desk: qualifying makes the grid") {
    Party party(3);
    net::RoomSettings settings = settingsFor(2);
    settings.qualifyingMinutes = 3;
    settings.grid = net::GridOrder::Qualifying;
    party[0].room->settle(settings);
    party[0].room->start();
    party.go(6.0);
    const auto lap = [&](std::size_t who, double ms, bool counts = true) {
        lcd::LapTimes& times = party[who].state.times;
        times.last = ms;
        times.lastCounts = counts;
        times.lap++;
        party.go(0.5);
    };
    for (std::size_t i = 0; i < 3; i++) {
        CHECK(party[i].qualifies == 1);
        REQUIRE(party[i].desk->qualifying());
        CHECK(party[i].desk->qualifying()->left > 160.0);
        CHECK(party[i].desk->qualifying()->left < 180.0);
        const auto progress = party[i].desk->progress(party[i].state);
        REQUIRE(progress);
        CHECK(progress->race != "practice");
    }
    lap(0, 62'000.0);
    lap(2, 61'000.0);
    // One that was deleted, one that is too short for any, and a slower one
    lap(1, 40'000.0, false);
    lap(1, 9'999.0);
    lap(1, 60'500.0);
    lap(1, 60'900.0);
    CHECK(party[1].desk->qualifying()->best == 60'500.0);
    REQUIRE(party[0].room->qualifying()->times);
    CHECK(party[0].room->qualifying()->times->size() == 3);
    party.go(190.0);
    for (std::size_t i = 0; i < 3; i++) {
        REQUIRE(party[i].begun.size() == 1);
        CHECK_FALSE(party[i].desk->qualifying());
    }
    CHECK(party[1].begun[0].slot == 0);
    CHECK(party[2].begun[0].slot == 1);
    CHECK(party[0].begun[0].slot == 2);
    REQUIRE(party[0].race().qualifiers.size() == 3);
    CHECK(party[0].race().qualifiers[0].lap == 60'500.0);
}

TEST_CASE("race desk: a wreck is out for everybody") {
    Party party(2);
    party[0].room->settle(settingsFor(2));
    party[0].room->start();
    party.go(45.0);
    party[1].state.damage = lcd::DamageReading{};
    party.go(1.0);
    CHECK_FALSE(party[1].desk->race()->hasRetired());
    party[1].state.damage->out = true;
    party.go(1.0);
    CHECK(party[1].desk->race()->hasRetired());
    party.finish(200.0);
    REQUIRE(party[0].race().results.size() == 2);
    CHECK(party[0].race().results[1].out);
    CHECK_FALSE(party[0].race().results[0].out);
    CHECK(party[1].race().results[1].out);
    CHECK(party[1].race().results[1].player);
}

TEST_CASE("race desk: the host's computer drivers race with everybody") {
    Party party(2);
    net::RoomSettings settings = settingsFor(2);
    settings.computerDrivers = 3;
    settings.computerSkill = 40;
    settings.collisions = net::Collisions::GhostFirstLap;
    settings.rules.emplace().damage = "full";
    party[0].room->settle(settings);
    // Too far behind to hear of anybody's end
    party[0].speed = 63.0;
    party[1].speed = 57.0;
    party[0].room->start();
    party.go(6.0);
    REQUIRE(party[0].begun.size() == 1);
    CHECK(party[0].begun[0].cars == 5);
    REQUIRE(party[0].begun[0].computers);
    const net::RaceDesk::Begins::Computers& they = *party[0].begun[0].computers;
    CHECK(they.places == std::vector<std::size_t>{2, 3, 4});
    CHECK(they.skill == 40.0);
    CHECK(they.collisions == net::Collisions::GhostFirstLap);
    CHECK(they.laps == 2);
    CHECK(they.minutes == 0);
    CHECK(they.stops == 0);
    REQUIRE(party[1].begun.size() == 1);
    CHECK_FALSE(party[1].begun[0].computers);
    CHECK(party[1].desk->computers().empty());
    for (std::size_t i = 0; i < 2; i++) {
        const std::vector<net::RoomRace::Driver> drivers = party[i].desk->race()->drivers();
        REQUIRE(drivers.size() == 5);
        for (std::size_t k = 2; k < 5; k++) {
            CHECK(net::isComputerId(drivers[k].peer));
            CHECK(drivers[k].code == party[0].desk->computers()[k - 2].code);
            CHECK(drivers[k].colour == party[0].desk->computers()[k - 2].colour);
        }
        // Each knows where it starts
        REQUIRE(party[i].desk->rules());
        CHECK(party[i].desk->rules()->slot("bot_2") == 3);
        CHECK(party[i].desk->rules()->slot("peer_1") == 1);
    }
    party.go(50.0);
    // The second one can't go on, and is taken away
    party[0].computers[1].out = true;
    party.go(3.0);
    party[0].computers[1].removed = true;
    party.go(3.0);
    for (std::size_t i = 0; i < 2; i++) {
        const std::vector<net::RoomRace::Driver> drivers = party[i].desk->race()->drivers();
        for (const RaceState::Standing& it : party[i].race().order) {
            CHECK(it.out == (drivers[it.car].peer == "bot_2"));
            if (it.out)
                CHECK(it.why == lcd::OutReason::Damage);
        }
    }
    CHECK_FALSE(party[0].desk->race()->flagIsOut());
    party.finish(300.0);
    for (std::size_t i = 0; i < 2; i++) {
        CHECK(party[i].race().official);
        // "bot_1", "peer_0", "bot_3", "peer_1", and who is out
        CHECK(places(party[i]) == "10312");
        CHECK(party[i].race().results[0].best == 40'000.0);
        CHECK(party[i].race().results[0].time == party[0].computers[0].finishedAt);
        CHECK(party[i].race().results[4].out);
        CHECK(party[i].desk->race()->flagIsOut());
        CHECK_FALSE(party[i].desk->race()->lastLap());
    }
    // Once more, with all of them
    party[0].room->restart(std::nullopt);
    party.go(6.0);
    REQUIRE(party[0].begun.size() == 2);
    REQUIRE(party[0].begun[1].computers);
    CHECK(party[0].begun[1].computers->places.size() == 3);
    CHECK(party[0].desk->computers().size() == 3);
    CHECK(std::ranges::none_of(party[1].race().order, &RaceState::Standing::out));
    // They go with the host
    party[0].desk->leave();
    party.go(1.0);
    CHECK(party[0].desk->computers().empty());
}

TEST_CASE("race desk: the computer's drivers have laps in a qualifying in which they don't drive") {
    Party party(2);
    net::RoomSettings settings = settingsFor(2);
    settings.computerDrivers = 2;
    settings.computerSkill = 100;
    settings.qualifyingMinutes = 3;
    settings.grid = net::GridOrder::Qualifying;
    CHECK_FALSE(party[0].desk->wantsUsualLap());
    party[0].room->settle(settings);
    party[0].room->start();
    party.go(6.0);
    CHECK(party[0].desk->computers().empty());
    CHECK(party[0].desk->wantsUsualLap());
    // Only the host sees to it
    CHECK_FALSE(party[1].desk->wantsUsualLap());
    party[0].desk->takeUsualLap(60'000.4);
    CHECK_FALSE(party[0].desk->wantsUsualLap());
    // Not twice
    party[0].desk->takeUsualLap(30'000.0);
    party.go(1.0);
    REQUIRE(party[1].room->qualifying()->times);
    const std::vector<net::QualifyingTime> times = *party[1].room->qualifying()->times;
    REQUIRE(times.size() == 4);
    for (std::size_t i = 0; i < 2; i++) {
        CHECK(net::isComputerId(times[i].peer));
        REQUIRE(times[i].lap);
        CHECK(*times[i].lap > 57'000.0);
        CHECK(*times[i].lap < 66'000.0);
        CHECK_FALSE(times[i + 2].lap);
    }
    party.go(190.0);
    REQUIRE(party[0].begun.size() == 1);
    REQUIRE(party[0].begun[0].computers);
    const std::vector<std::size_t>& at = party[0].begun[0].computers->places;
    REQUIRE(at.size() == 2);
    CHECK(at[times[0].peer == "bot_1" ? 0 : 1] == 0);
    CHECK(at[times[0].peer == "bot_1" ? 1 : 0] == 1);
    CHECK(party[0].begun[0].slot == 2);
}

TEST_CASE("race desk: a rolling start, penalties and laps that don't count") {
    Party party(2);
    net::RoomSettings settings = settingsFor(3);
    settings.start = net::StartKind::Rolling;
    party[0].room->settle(settings, true);
    party[0].room->start();
    // It rolls at that speed, from where the grid would be: nearer than a real one's
    party.go(6.0);
    CHECK(party[0].begun.at(0).rolling);
    while (party[0].race().phase == Phase::Lights)
        party.go(1.0);
    // By the drive
    party[0].own->speeding(60.0);
    party[0].own->spoil();
    party.go(1.0);
    CHECK(party[0].desk->race()->progress().penalty == 5.0);
    CHECK(std::ranges::any_of(party[0].race().calls, [](const lcd::RaceCall& call) {
        return call.why == lcd::RaceFault::PitSpeeding && call.car == 0;
    }));
    // The first lap was spoilt
    for (int i = 0; i < 100 && !party[0].race().order[0].last; i++)
        party.go(1.0);
    const auto mine = std::ranges::find_if(party[0].race().order, &RaceState::Standing::player);
    CHECK(mine->last);
    CHECK_FALSE(mine->best);
    party.finish(300.0);
    const auto hosts =
        std::ranges::find_if(party[1].race().results, [](const lcd::RaceResult& it) { return !it.player; });
    CHECK(hosts->penalty == 5.0);
}

TEST_CASE("race desk: race control's word reaches everybody, and a director's only by the host") {
    using Kind = net::CallKind;
    Party party(3);
    party[0].room->settle(settingsFor(4));
    REQUIRE(party[0].room->setDirector("peer_1", true));
    party[0].room->start();
    party.go(6.0);
    CHECK_FALSE(party[0].desk->wave({.kind = net::RaceFlagKind::FullCourseYellow, .limitKmh = 80}));
    while (party[0].race().phase == Phase::Lights)
        party.go(1.0);
    party.go(5.0);
    const auto flagAt = [&](std::size_t i) {
        return net::flagNow(party[i].desk->race()->flag(), party[i].desk->race()->clock().now);
    };

    // A guest who directs asks, one who doesn't can't
    const net::FlagOrder yellow{.kind = net::RaceFlagKind::FullCourseYellow, .limitKmh = 80};
    CHECK_FALSE(party[2].desk->wave(yellow));
    CHECK(party[1].desk->wave(yellow));
    party.go(1.0);
    for (std::size_t i = 0; i < 3; i++)
        CHECK(flagAt(i).isNeutral());
    CHECK(party[0].desk->wave({.kind = net::RaceFlagKind::Green}));
    party.go(12.0);
    for (std::size_t i = 0; i < 3; i++)
        CHECK_FALSE(flagAt(i).isNeutral());

    CHECK_FALSE(party[2].desk->direct("peer_0", {.kind = Kind::TimePenalty, .seconds = 5}));
    CHECK(party[1].desk->direct("peer_0", {.kind = Kind::TimePenalty, .seconds = 15}));
    CHECK(party[0].desk->direct("peer_1", {.kind = Kind::ToPits}));
    CHECK(party[0].desk->direct("peer_2", {.kind = Kind::Disqualified}));
    party.go(1.0);
    CHECK(party[0].toPits == 0);
    CHECK(party[1].toPits == 1);
    CHECK(party[2].toPits == 0);
    for (std::size_t i = 0; i < 3; i++) {
        CHECK(party[i].desk->race()->calls().isOut("peer_2"));
        CHECK_FALSE(party[i].desk->race()->calls().isOut("peer_1"));
        CHECK(party[i].desk->race()->calls().open("peer_0").size() == 1);
    }
    CHECK(party[2].desk->race()->hasRetired());
    party.finish(400.0);
    for (std::size_t i = 0; i < 3; i++) {
        CHECK(places(party[i]) == "102");
        for (const lcd::RaceResult& result : party[i].race().results)
            CHECK(result.penalty ==
                  (party[i].desk->race()->drivers()[result.car].peer == "peer_0" ? 15.0 : 0.0));
    }
}

TEST_CASE("race desk: the host judges what two cars have told it of their touch") {
    using Kind = net::CallKind;
    Party party(3);
    net::RoomSettings settings = settingsFor(20);
    settings.rules.emplace();
    settings.rules->stewards = true;
    settings.rules->penalties = true;
    party[0].room->settle(settings);
    party[0].speed = 62.0;
    party[1].speed = 55.0;
    party[2].speed = 50.0;
    party[0].room->start();
    party.go(6.0);
    // Nobody is judged before the start
    party[1].desk->touched("peer_1", "peer_2", 9.0);
    while (party[0].race().phase == Phase::Lights)
        party.go(0.5);
    party.go(5.0);
    CHECK(party[0].desk->race()->calls().all().empty());

    // `behind` runs into `before`, which loses much of its speed
    const auto ram = [&](std::size_t behind, std::size_t before) {
        const auto gap = [&] {
            return lcd::wrap(party[before].state.place.s - party[behind].state.place.s, pad().length());
        };
        party[before].speed = 50.0;
        // Not by a whole lap, which would bring blue flags
        party[behind].speed = 5.0;
        while (gap() > 100.0 || gap() < 20.0)
            party.go(0.1);
        party[behind].speed = 58.0;
        for (int i = 0; i < 4000 && gap() > 4.7; i++)
            party.go(0.016);
        REQUIRE(gap() < 5.0);
        REQUIRE(gap() > 4.0);
        // Both tell of it, more than once
        for (int i = 0; i < 3; i++) {
            party[behind].desk->touched(party[behind].peer, party[before].peer, 8.0);
            party[before].desk->touched(party[before].peer, party[behind].peer, 8.0);
            party[behind].speed = 45.0;
            party[before].speed = 25.0;
            party.go(0.1);
        }
        party.go(5.0);
    };
    const auto of = [&](std::size_t at, Kind kind) {
        std::string out;
        for (const net::Call& call : party[at].desk->race()->calls().all())
            if (call.kind == kind)
                out += call.peer.back();
        return out;
    };
    ram(2, 1);
    for (std::size_t i = 0; i < 3; i++) {
        INFO(i);
        CHECK(of(i, Kind::Investigation).size() == 1);
        CHECK(of(i, Kind::TimePenalty) == "2");
        CHECK(party[i].desk->race()->calls().all().back().other == "peer_1");
    }
    // The host is judged as anybody is
    ram(0, 2);
    for (std::size_t i = 0; i < 3; i++) {
        INFO(i);
        CHECK(of(i, Kind::TimePenalty) == "20");
        CHECK(party[i].desk->race()->calls().all().back().reason == net::CallReason::Collision);
    }
    // A flag that somebody takes no notice of
    REQUIRE(party[0].desk->wave({.kind = net::RaceFlagKind::FullCourseYellow, .limitKmh = 80}));
    for (const auto& one : party.all)
        one->speed = 20.0;
    party[1].speed = 60.0;
    party.go(25.0);
    for (std::size_t i = 0; i < 3; i++) {
        INFO(i);
        const std::vector<net::Call> all = party[i].desk->race()->calls().all();
        CHECK(std::ranges::any_of(all, [](const net::Call& call) {
            return call.peer == "peer_1" && call.reason != net::CallReason::Contact &&
                   call.kind != Kind::Investigation;
        }));
        CHECK(std::ranges::none_of(
            all, [](const net::Call& call) { return call.peer == "peer_0" && call.kind == Kind::Warning; }));
    }
    // Somebody back in the room is told of every call again
    party[1].connect();
    party.join(party[1]);
    party.go(5.0);
    REQUIRE(party[1].desk->race() != nullptr);
    CHECK(party[1].desk->race()->calls().all().size() >= 8);
    CHECK(std::ranges::equal(party[1].desk->race()->calls().all(), party[0].desk->race()->calls().all(), {},
                             &net::Call::number, &net::Call::number));
}

TEST_CASE("race desk: no message from outside ends the program, or the room") {
    // LCD_ROOM_RUBBISH=3000000 for a long run, LCD_ROOM_RUBBISH_SEED for another
    const char* const wanted = std::getenv("LCD_ROOM_RUBBISH");
    const char* const seed = std::getenv("LCD_ROOM_RUBBISH_SEED");
    const long most = wanted != nullptr ? std::atol(wanted) : 30'000;
    Spoiler spoiler{.dice = std::mt19937(seed != nullptr ? static_cast<unsigned>(std::atoi(seed)) : 1U)};
    long sent = 0;
    for (int round = 0; sent < most; round++) {
        Party party(3);
        net::RoomSettings settings = settingsFor(1);
        settings.computerDrivers = round % 3;
        settings.start = round % 2 == 0 ? net::StartKind::Rolling : net::StartKind::Standing;
        settings.rules.emplace();
        settings.rules->stewards = true;
        settings.rules->penalties = true;
        settings.watchDelay = round % 4 == 0 ? 15 : 0;
        party[0].room->settle(settings);
        party[0].room->setDirector("peer_1", true);
        if (round % 5 == 4)
            party[0].room->startQualifying();
        else
            party[0].room->start();
        // What was really said is what the rest is made from
        std::vector<net::wire::PeerText> words;
        std::vector<net::wire::PeerBytes> cars;
        party.overheard = [&](Computer&, const net::WireEvent& event) {
            if (const auto* said = std::get_if<net::wire::PeerText>(&event)) {
                if (words.size() < 3000)
                    words.push_back(*said);
                else
                    words[spoiler.below(words.size())] = *said;
            } else if (const auto* car = std::get_if<net::wire::PeerBytes>(&event)) {
                if (cars.size() < 1000)
                    cars.push_back(*car);
                else
                    cars[spoiler.below(cars.size())] = *car;
            }
        };
        party.go(4.0);
        REQUIRE(!words.empty());
        party[1].desk->touched("peer_1", "peer_0", 5.0);
        party[1].desk->wave({.kind = net::RaceFlagKind::FullCourseYellow, .limitKmh = 80});
        party[1].desk->direct("peer_2", {.kind = net::CallKind::TimePenalty, .seconds = 5});
        // The third one sends rubbish, and so do a server and the host. As much as is listened to: a link that
        // says more in a second isn't heard
        const auto send = [&](Computer& to, const std::string& link, bool text) {
            if (text) {
                const std::string said = spoiler.spoilt(words[spoiler.below(words.size())].text,
                                                        words[spoiler.below(words.size())].text);
                if (spoiler.below(6) == 0)
                    to.wire->say(net::wire::SocketText{said});
                else
                    to.wire->say(net::wire::PeerText{link, said});
            } else if (!cars.empty()) {
                const auto bytes = spoiler.spoilt(cars[spoiler.below(cars.size())].bytes,
                                                  cars[spoiler.below(cars.size())].bytes);
                if (spoiler.below(6) == 0)
                    to.wire->say(net::wire::SocketBytes{bytes});
                else
                    to.wire->say(net::wire::PeerBytes{link, bytes});
            }
            sent++;
        };
        for (int i = 0; i < 1200 && sent < most; i++) {
            for (const bool text : {true, false, false, false}) {
                send(party[0], "room_guest_" + party[2].token, text);
                send(party[1 + spoiler.below(2)], "room_host", text);
            }
            party.go(0.06);
        }
        // A host who was lied to still has a room, in which others race to the end
        party.overheard = {};
        party[0].room->end();
        party.go(1.0);
        REQUIRE(party[0].room->isHost());
        REQUIRE(party[0].room->lobby());
        CHECK(party[0].room->lobby()->players.size() <= 3);
        party[0].room->removePlayer("peer_2");
        party[2].dead = true;
        party.all.push_back(std::make_unique<Computer>(3, 9000.0));
        party[3].speed = 60.0;
        party.join(party[3]);
        party.go(2.0);
        settings = settingsFor(1);
        party[0].room->settle(settings);
        party[0].room->startRace();
        party.go(3.0);
        REQUIRE(party[0].desk->race() != nullptr);
        // (A minute longer for whoever was led to believe that it is over)
        for (int i = 0; i < 240 && !(party[0].desk->state() != nullptr && party[0].desk->state()->closed); i++)
            party.go(1.0);
        CHECK(party[0].race().closed);
        CHECK(std::ranges::any_of(party[3].desk->race()->drivers(),
                                  [](const auto& driver) { return driver.peer == "peer_3"; }));
    }
}

TEST_CASE("race desk: a race on another circuit isn't for this car") {
    Party party(2);
    party[1].desk->setRoad(&pad(), "elsewhere");
    party[0].room->settle(settingsFor(2));
    party[0].room->start();
    party.go(6.0);
    CHECK(party[0].begun.size() == 1);
    CHECK(party[1].begun.empty());
    CHECK(party[1].desk->race() == nullptr);
    // Nor for one who left the circuit
    party[0].desk->setRoad(nullptr, "");
    party.go(1.0);
    CHECK(party[0].desk->race() == nullptr);
    CHECK(party[0].left == 1);
}

TEST_CASE("race desk: the host starts it again, and everything counts from nothing") {
    Party party(3);
    party[0].room->settle(settingsFor(2));
    party[0].room->start();
    party.go(6.0);
    // From behind the line
    for (const RaceState::Standing& it : party[1].race().order)
        CHECK(it.distance < 0.0);
    while (party[0].race().phase == Phase::Lights)
        party.go(1.0);
    const auto called = [&] {
        party[1].own->speeding(60.0);
        party[1].own->spoil();
        party.go(1.0);
        const std::vector<lcd::RaceCall>& calls = party[1].race().calls;
        const auto count = std::ranges::count(calls, lcd::RaceFault::PitSpeeding, &lcd::RaceCall::why);
        const auto it = std::ranges::find(calls, lcd::RaceFault::PitSpeeding, &lcd::RaceCall::why);
        CHECK((it == calls.end() || it->car == 0));
        return count;
    };
    CHECK(called() == 1);
    party.go(20.0);
    party[0].room->restart(std::nullopt);
    party.go(6.0);
    for (std::size_t i = 0; i < 3; i++) {
        REQUIRE(party[i].begun.size() == 2);
        CHECK(party[i].begun[1].run != party[i].begun[0].run);
        CHECK(party[i].left == 0);
        CHECK(party[i].race().phase == Phase::Lights);
        for (const RaceState::Standing& it : party[i].race().order)
            CHECK(it.distance < 0.0);
    }
    while (party[0].race().phase == Phase::Lights)
        party.go(1.0);
    CHECK_FALSE(party[1].desk->race()->progress().penalty);
    CHECK(called() == 1);
    party.finish(300.0);
    CHECK(places(party[2]) == "021");
    const auto mine = std::ranges::find_if(party[1].race().results, &lcd::RaceResult::player);
    CHECK(mine->penalty == 5.0);
}

TEST_CASE("race desk: who comes during a race watches it") {
    Party party(2);
    party[0].room->settle(settingsFor(2));
    party[0].room->start();
    party.go(45.0);
    party.all.push_back(std::make_unique<Computer>(2, 9000.0));
    party[2].speed = 50.0;
    party.join(party[2]);
    party.go(5.0);
    CHECK(party[2].begun.empty());
    REQUIRE(party[2].desk->race() != nullptr);
    CHECK(party[2].desk->hidden());
    CHECK_FALSE(party[2].desk->drives());
    REQUIRE(party[2].race().order.size() == 2);
    CHECK(party[2].race().phase == Phase::Racing);
    const double at = party[2].race().order[0].distance;
    CHECK(at > 100.0);
    party.go(2.0);
    CHECK(party[2].race().order[0].distance > at + 50.0);
    // The host's race knows nothing of them
    CHECK(party[0].race().order.size() == 2);
}

TEST_CASE("race desk: a host who only watches still drives the computer's drivers") {
    Party party(2);
    net::RoomSettings settings = settingsFor(1);
    settings.computerDrivers = 2;
    party[0].room->settle(settings);
    party[0].room->setWatching(true);
    party.go(1.0);
    party[0].room->start();
    party.go(6.0);
    REQUIRE(party[0].begun.size() == 1);
    CHECK(party[0].begun[0].outside);
    CHECK(party[0].begun[0].cars == 3);
    // Behind them all
    CHECK(party[0].begun[0].slot == 3);
    REQUIRE(party[0].begun[0].computers);
    CHECK(party[0].begun[0].computers->places.size() == 2);
    CHECK(party[0].desk->race()->watches());
    CHECK_FALSE(party[0].desk->drives());
    REQUIRE(party[1].begun.size() == 1);
    CHECK_FALSE(party[1].begun[0].outside);
    party.finish(200.0);
    for (std::size_t i = 0; i < 2; i++) {
        CHECK(party[i].race().official);
        CHECK(places(party[i]) == "112");
        CHECK(party[i].race().results[0].time == party[0].computers[0].finishedAt);
        CHECK(party[i].race().results.size() == 3);
    }
    // The drive is told when it is over
    party[0].room->end();
    party.go(1.0);
    CHECK(party[0].left == 1);
    CHECK(party[0].desk->computers().empty());

    // Without any there is nothing for its car to do
    settings.computerDrivers = 0;
    party[0].room->settle(settings);
    party[0].room->start();
    party.go(6.0);
    CHECK(party[0].desk->race()->watches());
    CHECK(party[0].begun.size() == 1);
    party[0].room->end();
    party.go(1.0);
    CHECK(party[0].left == 1);
}

TEST_CASE("race desk: what a car says of itself while it qualifies") {
    Party party(2);
    net::RoomSettings settings = settingsFor(2);
    settings.qualifyingMinutes = 3;
    party[0].room->settle(settings);
    CHECK_FALSE(party[1].desk->progress(party[1].state));
    CHECK_FALSE(party[1].desk->startsAt());
    CHECK_FALSE(party[1].desk->lightsAt());
    party[0].room->start();
    party.go(6.0);
    party[1].state.times.last = 61'000.0;
    party[1].state.times.lastCounts = true;
    party[1].state.times.lap++;
    party.go(1.0);
    const auto said = party[1].desk->progress(party[1].state);
    REQUIRE(said);
    CHECK(said->race == party[0].room->qualifying()->id);
    CHECK(said->best == 61'000.0);
    CHECK(said->distance == doctest::Approx(party[1].state.place.s).epsilon(0.001));
    CHECK(said->compound == "soft");
    // Then the race, which has nothing of it
    party[0].room->startRace();
    party.go(6.0);
    CHECK_FALSE(party[1].desk->qualifying());
    CHECK(party[1].desk->startsAt());
    CHECK(party[1].desk->progress(party[1].state)->race == party[0].room->race()->id);
}
