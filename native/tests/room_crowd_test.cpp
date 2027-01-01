#include "content/track_file.hpp"
#include "net/race_desk.hpp"
#include "online/rtc_wire.hpp"
#include "room_server.hpp"
#include "sim/lap_ring.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

/// A full room over the real network. The cars only roll round, each a little slower than the one before it.
/// For a look at it with the program: LCD_ROOM_SERVER=ws://127.0.0.1:8787/api LCD_ROOM_CODE=CROWD
/// LCD_ROOM_PLAYERS=20 LCD_ROOM_SECONDS=60, and the program with --room-join CROWD --room-watch
namespace {

namespace net = lcd::net;
using Clock = std::chrono::steady_clock;

double nowMs() {
    return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count();
}

double numberFrom(const char* name, double usual) {
    const char* const text = std::getenv(name);
    return text != nullptr ? std::atof(text) : usual;
}

const lcd::Track& pad() {
    static const lcd::Track made{lcd::loadTrack(std::filesystem::path(LCD_REPOSITORY) /
                                                "test-content/tracks/test_pad/track_data.json")};
    return made;
}

struct Racer {
    Racer(const std::string& server, int place)
        : number(place), peer("crowd_" + std::to_string(place)), random(static_cast<unsigned>(place) + 1U),
          connection(wire, net::RoomConnection::newTokens(), server, [this] { return chance(random); }),
          room(wire, connection, peer, static_cast<int>(numberFrom("LCD_ROOM_PHYSICS", 539)),
               [this] { return chance(random); }),
          desk(room), at(pad().length() - 10.0 - 8.0 * place) {
        code = "C" + std::string(place < 10 ? "0" : "") + std::to_string(place);
        room.setDriver({"Crowd " + std::to_string(place), code, colour()}, "vw-scirocco-gtx", "test_pad", {});
        desk.setRoad(&pad(), "test_pad");
    }

    std::string colour() const {
        constexpr std::string_view kDigits = "0123456789ABCDEF";
        std::string out = "#";
        for (int i = 0; i < 6; i++)
            out += kDigits[static_cast<std::size_t>((number * 7 + i * (number + 3)) % 16)];
        return out;
    }

    void step() {
        const double now = nowMs();
        const double seconds = last ? std::min(0.1, (now - *last) / 1000.0) : 0.0;
        last = now;
        room.hear(now);
        for (const net::RoomNews& one : room.news())
            desk.take(one);
        for (const net::RaceDesk::Order& order : desk.orders())
            if (const auto* begins = std::get_if<net::RaceDesk::Begins>(&order)) {
                own.emplace(lcd::OwnRace::Start{.run = begins->run,
                                                .slot = begins->slot,
                                                .cars = begins->cars,
                                                .rolling = begins->rolling,
                                                .penalties = begins->rules.penalties,
                                                .limits = {},
                                                .backAt = begins->backAt});
                at = pad().length() - 10.0 - 8.0 * static_cast<double>(begins->slot);
            } else if (std::holds_alternative<net::RaceDesk::Leaves>(order)) {
                own.reset();
            }
        if (own) {
            own->set({.lights = desk.lightsAt() ? std::optional(*desk.lightsAt() / 1000.0) : std::nullopt,
                      .starts = desk.startsAt() ? std::optional(*desk.startsAt() / 1000.0) : std::nullopt,
                      .race = desk.state(),
                      .over = desk.race()->hasFinished(),
                      .out = desk.race()->hasRetired()});
            own->step(now / 1000.0);
        }
        lcd::DriveState state;
        if (own)
            state.ownRace = own->reading({}, 0.0, false);
        state.place.forwards = own && own->started() ? 45.0 - 0.3 * number : 0.0;
        at = lcd::wrap(at + state.place.forwards * seconds, pad().length());
        state.place.s = at;
        const net::RaceDesk::Own mine{.car = state, .autopilot = false};
        desk.follow(now, &mine);

        const lcd::TrackSample road = pad().sampleAt(at);
        const double half = 0.5 * std::atan2(road.tangent.x, road.tangent.z);
        const double side = number % 2 == 0 ? 2.0 : -2.0;
        net::CarPacket packet;
        packet.position = {road.position.x + road.tangent.z * side, road.position.y + 0.45,
                           road.position.z - road.tangent.x * side};
        packet.velocity = {road.tangent.x * state.place.forwards, 0.0, road.tangent.z * state.place.forwards};
        packet.turn = {0.0, std::sin(half), 0.0, std::cos(half)};
        packet.along = at;
        packet.speedKmh = state.place.forwards * 3.6;
        packet.throttle = 0.6;
        packet.info.code = code;
        packet.info.colour = colour();
        packet.info.vehicle = "vw-scirocco-gtx";
        packet.info.track = "test_pad";
        packet.info.race = desk.progress(state);
        const std::vector<const net::RemoteCar*>& cars = room.frame(now, desk.hidden() ? nullptr : &packet);
        seen = std::ranges::count_if(cars, [](const net::RemoteCar* car) { return !car->silent; });
        desk.see(cars, desk.hidden() ? nullptr : &packet);
    }

    int number;
    std::string peer;
    std::string code;
    std::mt19937 random;
    std::uniform_real_distribution<double> chance;
    lcd::online::RtcWire wire;
    net::RoomConnection connection;
    net::Room room;
    net::RaceDesk desk;
    std::optional<lcd::OwnRace> own;
    double at;
    std::optional<double> last;
    std::ptrdiff_t seen = 0;
};

} // namespace

TEST_CASE("a full room: everybody sees all the others in its race") {
    const char* const server = std::getenv("LCD_ROOM_SERVER");
    std::optional<lcd::test::RoomServer> small;
    if (server == nullptr)
        small.emplace();
    const auto players = static_cast<std::size_t>(numberFrom("LCD_ROOM_PLAYERS", 12));
    const double seconds = numberFrom("LCD_ROOM_SECONDS", 4);
    const double wait = numberFrom("LCD_ROOM_WAIT", 0);
    std::vector<std::unique_ptr<Racer>> all;
    const auto run = [&all](double longest, const auto& until) {
        const double end = nowMs() + longest * 1000.0;
        while (nowMs() < end && !until()) {
            const double began = nowMs();
            for (const auto& one : all)
                one->step();
            std::this_thread::sleep_for(
                std::chrono::duration<double, std::milli>(std::max(1.0, 1000.0 / 60.0 - (nowMs() - began))));
        }
        return until();
    };
    for (std::size_t i = 0; i < players; i++)
        all.push_back(
            std::make_unique<Racer>(small ? small->address() : std::string(server), static_cast<int>(i)));
    const char* const wanted = std::getenv("LCD_ROOM_CODE");
    net::Room& host = all[0]->room;
    const std::string code = host.host(wanted != nullptr ? wanted : "", "");
    REQUIRE(run(15.0, [&] { return host.lobby().has_value() && all[0]->connection.serverIsOpen(); }));
    net::RoomSettings settings;
    settings.track = "test_pad";
    settings.laps = 50;
    settings.start = net::StartKind::Rolling;
    settings.rules.emplace();
    settings.rules->stewards = true;
    host.settle(settings, true);
    // One more, who only watches, gets the cars from the host
    const auto racers = static_cast<std::ptrdiff_t>(players);
    all.push_back(
        std::make_unique<Racer>(small ? small->address() : std::string(server), static_cast<int>(players)));
    all.back()->room.setWatching(true);
    for (std::size_t i = 1; i < all.size(); i++) {
        all[i]->room.join(code, "");
        run(0.1, [] { return false; });
    }
    REQUIRE(run(30.0, [&] { return host.lobby() && host.lobby()->players.size() > players; }));
    run(wait, [] { return false; });
    host.startRace();
    REQUIRE(run(40.0, [&] {
        return std::ranges::all_of(
            all, [&](const auto& one) { return one->seen >= racers - (one->room.watching() ? 0 : 1); });
    }));
    // And they stay
    std::size_t pictures = 0;
    std::size_t whole = 0;
    double busiest = 0.0;
    double before = nowMs();
    run(seconds, [&] {
        const double now = nowMs();
        busiest = std::max(busiest, now - before);
        before = now;
        for (const auto& one : all) {
            pictures++;
            const bool sees = one->seen >= racers - (one->room.watching() ? 0 : 1);
            whole += sees ? 1U : 0U;
        }
        return false;
    });
    MESSAGE(players << " players, " << pictures << " pictures, all seen in " << whole << ", longest step "
                    << busiest << " ms");
    // (The web's server run on one computer sends its bundles late now and then)
    if (small)
        CHECK(static_cast<double>(whole) > 0.98 * static_cast<double>(pictures));
    for (const auto& one : all) {
        INFO(one->code);
        REQUIRE(one->desk.state() != nullptr);
        CHECK(one->desk.state()->order.size() == players);
    }
}
