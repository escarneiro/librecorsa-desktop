#include "made_up_wire.hpp"
#include "net/room.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The room by itself, and whole rooms gone through again as the web version's own played them
// (tools/room-reference.ts): each player hears and does the same at the same moments, and has to say, tell
// and show the same

namespace {

namespace net = lcd::net;
namespace said = net::said;
using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;

const Json& reference() {
    static const Json all = [] {
        const char* other = std::getenv("LCD_ROOM_REFERENCE");
        const std::string file =
            other != nullptr ? other : LCD_REPOSITORY "/native/tests/room_reference.json";
        std::ifstream in(file, std::ios::binary);
        REQUIRE_MESSAGE(in, file);
        return Json::parse(in);
    }();
    return all;
}

Bytes unhex(const std::string& text) {
    Bytes out;
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        std::uint8_t byte = 0;
        std::from_chars(text.data() + i, text.data() + i + 2, byte, 16);
        out.push_back(byte);
    }
    return out;
}
std::string hexed(const Bytes& bytes) {
    static constexpr std::string_view kDigits = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t byte : bytes) {
        out += kDigits[byte >> 4U];
        out += kDigits[byte & 15U];
    }
    return out;
}

template <class T> T message(const Json& json) {
    const auto read = net::readEnvelope(Json{{"ctl", json}, {"from", "x"}}.dump());
    REQUIRE(read.has_value());
    REQUIRE(std::holds_alternative<T>(read->message));
    return std::get<T>(read->message);
}
std::optional<std::string> textOf(const Json& json) {
    return json.is_null() ? std::nullopt : std::optional(json.get<std::string>());
}

/// The news that the web's callbacks tell too, as the reference writes them
struct Told {
    Json& out;
    void operator()(const said::StatusChanged&) const {}
    void operator()(const said::LobbyChanged&) const {}
    void operator()(const said::Token&) const {}
    void operator()(const said::RaceStarted& e) const { out.push_back({"start", e.start.id}); }
    void operator()(const said::RaceEnded& e) const { out.push_back({"ended", e.race}); }
    void operator()(const said::QualifyingStarted& e) const { out.push_back({"qualifying", e.session.id}); }
    void operator()(const said::QualifyingEnded& e) const { out.push_back({"qualified", e.session}); }
    void operator()(const said::CarFinished& e) const {
        out.push_back({"finish", e.peer, e.finish.race, e.finish.time});
    }
    void operator()(const said::ResultCame& e) const {
        out.push_back({"result", e.result.race, e.result.rows.size()});
    }
    void operator()(const said::CallCame& e) const {
        out.push_back({"call", e.call.race, e.call.call.number});
    }
    void operator()(const said::TouchReported& e) const { out.push_back({"touch", e.peer, e.touch.other}); }
    void operator()(const said::CallAsked& e) const { out.push_back({"order", e.peer, e.order.peer}); }
    void operator()(const said::FlagWanted& e) const {
        out.push_back(
            {"flag", e.peer, std::string(net::kRaceFlagWords[static_cast<std::size_t>(e.flag.flag.kind)])});
    }
    void operator()(const said::FlagIgnored& e) const {
        out.push_back({"breach", e.peer, e.breach.flag, e.breach.why});
    }
    void operator()(const said::BackAgain& e) const { out.push_back({"back", e.peer, e.race}); }
    void operator()(const said::RecordCame& e) const {
        out.push_back({"record", e.record.race, e.record.car.has_value()});
    }
    void operator()(const said::CarRefused& e) const {
        out.push_back({"rule", e.rule.carClass, e.rule.vehicle ? Json(*e.rule.vehicle) : Json(),
                       e.track ? Json(*e.track) : Json()});
    }
    void operator()(const said::Removed&) const { out.push_back({"removed"}); }
};

class Player {
public:
    Player(const std::string& peer, const Json& words)
        : words_(words), connection_(wire_, {"h", "g"}, "wss://a/api", [] { return 0.5; }),
          room_(wire_, connection_, peer, reference().at("physics"), [this] {
              const double x = draw_ < draws_.size() ? draws_[draw_].get<double>() : 0.5;
              draw_++;
              return x;
          }) {
        room_.setPace(5.0);
        room_.setSeats([](const std::string& track) { return reference().at("seats").value(track, 20); });
        room_.setHasTrack([](const net::RoomSettings& settings) {
            return std::ranges::any_of(reference().at("known"),
                                       [&](const Json& one) { return one == settings.track; });
        });
    }

    /// @returns what differs from the web's, or nothing
    std::string goThrough(const Json& event) {
        const double now = event[0];
        const std::string kind = event[1];
        const Json& args = event[2];
        draws_ = event[3];
        draw_ = 0;
        wire_.said.clear();
        wire_.states.clear();
        wire_.messages.clear();
        wire_.cars.clear();
        wire_.dropped.clear();
        const Json result = act(now, kind, args);
        std::string wrong;
        const auto same = [&](std::string_view what, const Json& ours, const Json& theirs) {
            if (ours != theirs && wrong.empty())
                wrong = std::string(what) + ": " + ours.dump().substr(0, 200000) +
                        "\n   there: " + theirs.dump().substr(0, 200000);
        };
        same("draws", draw_, draws_.size());

        // What went out, by where it went
        std::map<std::string, Json> ours;
        std::map<std::string, Json> theirs;
        for (const std::string& text : wire_.said)
            if (text.starts_with("{") && !text.starts_with(R"({"t":"signal")"))
                ours["server"].push_back(Json::parse(text));
        for (const Bytes& bytes : wire_.states)
            ours["server states"].push_back(hexed(bytes));
        for (const auto& [link, text] : wire_.messages)
            ours[link].push_back(Json::parse(text));
        for (const auto& [link, bytes] : wire_.cars)
            ours[link + " states"].push_back(hexed(bytes));
        for (const std::string& link : wire_.dropped)
            ours["dropped"].push_back(link);
        for (const Json& out : event[4]) {
            const std::string to = out[0];
            const std::string& text = word(out[1]);
            if (to == "drop")
                theirs["dropped"].push_back(text);
            else if (text.starts_with("{"))
                theirs[to].push_back(Json::parse(text));
            else
                theirs[to + " states"].push_back(text);
        }
        if (kind == "unlinked" || kind == "leave" || kind == "join" || kind == "host") {
            // Who closes what then is the connection's affair
            ours.erase("dropped");
            theirs.erase("dropped");
        }
        same("sent", ours, theirs);

        Json news = Json::array();
        for (const net::RoomNews& one : room_.news()) {
            std::visit(Told{news}, one);
            lobbyChanged_ = lobbyChanged_ || std::holds_alternative<said::LobbyChanged>(one);
        }
        same("news", news, event[5]);

        const Json& state = event[6];
        if (lobbyChanged_ || state[0] != lobbyWord_) {
            lobbyWord_ = state[0];
            lobbyChanged_ = false;
            const Json lobby =
                room_.lobby()
                    ? Json::parse(net::writeEnvelope({*room_.lobby(), "x", {}})).at("ctl").at("lobby")
                    : Json();
            same("lobby", lobby, lobbyWord_ < 0 ? Json() : Json::parse(word(lobbyWord_)));
        }
        same("race", room_.race() ? Json(room_.race()->id) : Json(), state[1]);
        same("qualifying", room_.qualifying() ? Json(room_.qualifying()->id) : Json(), state[2]);
        same("host's time", room_.hostTime(now), state[3]);
        same("knows the clock", room_.knowsClock(), state[4]);
        same("watching", room_.watching(), state[5]);
        same("director", room_.isDirector(), state[6]);
        same("delay", room_.watchDelay(), state[7]);
        same("host", room_.isHost(), state[8]);
        if (kind == "frame" || kind == "settle")
            same("result", result, kind == "settle" ? Json::parse(event[7].get<std::string>()) : event[7]);
        return wrong;
    }

private:
    const std::string& word(const Json& index) const {
        return words_.at(index.get<std::size_t>()).get_ref<const std::string&>();
    }

    Json act(double now, const std::string& kind, const Json& a) {
        if (kind == "message") {
            wire_.say(net::wire::PeerText{a[0], word(a[1])});
        } else if (kind == "states") {
            wire_.say(net::wire::PeerBytes{a[0], unhex(word(a[1]))});
        } else if (kind == "server") {
            wire_.server(word(a[0]));
        } else if (kind == "server states") {
            wire_.say(net::wire::SocketBytes{unhex(word(a[0]))});
        } else if (kind == "linked") {
            const std::string link = a[0];
            if (link != "room_host")
                wire_.server(R"({"t":"signal","from":")" + link.substr(11) +
                             R"(","data":{"sdp":{"type":"offer","sdp":"x"}}})");
            else
                wire_.server(R"({"t":"signal","data":{"sdp":{"type":"answer","sdp":"x"}}})");
            wire_.link(link);
        } else if (kind == "unlinked") {
            wire_.say(net::wire::StatesClosed{a[0]});
        }
        if (kind == "frame") {
            std::optional<net::CarPacket> own;
            if (a[0] >= 0) {
                net::DecodedPacket got = net::decodePacket(unhex(word(a[0])), memory_);
                REQUIRE(got.result == net::DecodedPacket::Result::Good);
                own = std::move(got.packet);
            }
            std::vector<net::CarPacket> computers;
            for (const Json& one : a[1]) {
                net::DecodedPacket got = net::decodePacket(unhex(word(one)), memory_);
                REQUIRE(got.result == net::DecodedPacket::Result::Good);
                computers.push_back(std::move(got.packet));
            }
            Json drawn = Json::array();
            for (const net::RemoteCar* car : room_.frame(now, own ? &*own : nullptr, computers))
                drawn.push_back(
                    {car->peer, car->position.x, car->info.name ? Json(*car->info.name) : Json()});
            Json quality = Json::array();
            for (const net::Room::Quality& one : room_.quality())
                quality.push_back({one.peer, one.name, one.code, one.trip ? Json(*one.trip) : Json(),
                                   one.loss, one.jitter, one.relayed});
            return {drawn, quality};
        }
        room_.hear(now);
        if (kind == "driver") {
            room_.setDriver({a[0], a[1], a[2]}, textOf(a[3]), textOf(a[4]), {});
        } else if (kind == "host") {
            room_.setKept(a[0].is_null() ? std::nullopt : net::Room::readKept(a[0].get<std::string>()));
            room_.host("ABCDEF", "");
        } else if (kind == "leave") {
            room_.leave();
        } else if (kind == "join") {
            room_.join("ABCDEF", "");
        } else if (kind == "settle") {
            room_.settle(net::readSettings(a[0].get<std::string>(), net::RoomKind::Private), a[1]);
            // (The web keeps them only once they are as the room has them)
            Json kept = Json::parse(net::Room::writeKept(room_.settings(), room_.startChosen()));
            CHECK(kept.at("settings").at("trackId") == "");
            kept.at("settings").erase("trackId");
            return kept;
        } else if (kind == "start") {
            room_.start();
        } else if (kind == "call off") {
            room_.callOff();
        } else if (kind == "race") {
            room_.startRace();
        } else if (kind == "qualify") {
            room_.startQualifying();
        } else if (kind == "end") {
            room_.end();
        } else if (kind == "restart") {
            room_.restart(a[0].is_null() ? std::nullopt
                                         : std::optional(a[0].get<std::vector<std::string>>()));
        } else if (kind == "kick") {
            room_.removePlayer(a[0].get<std::string>());
        } else if (kind == "director") {
            room_.setDirector(a[0].get<std::string>(), a[1]);
        } else if (kind == "raise") {
            // As a lobby brings it
            const Json lobby{{"type", "lobby"},
                             {"lobby",
                              {{"hostId", "h"},
                               {"players", Json::array({{{"peerId", "h"}, {"name", "x"}}})},
                               {"settings", Json::object()},
                               {"raceFlag", Json::parse(a[0].get<std::string>())}}}};
            room_.setFlag(message<net::Lobby>(lobby).flag);
        } else if (kind == "result") {
            room_.sendResult(message<net::Result>(Json::parse(a[0].get<std::string>())));
        } else if (kind == "call") {
            room_.sendCall(message<net::Called>(Json::parse(a[0].get<std::string>())), textOf(a[1]));
        } else if (kind == "record") {
            const auto record = message<net::Resume>(Json::parse(a[1].get<std::string>()));
            room_.sendRecord(a[0], record.race, record.car);
        } else if (kind == "watch") {
            room_.setWatching(a[0]);
        } else if (kind == "ready") {
            room_.setReady(a[0]);
        } else if (kind == "lap") {
            room_.reportLap(a[0]);
        } else if (kind == "finish") {
            room_.reportFinish(message<net::Finished>(Json::parse(a[0].get<std::string>())));
        } else if (kind == "touch") {
            room_.reportTouch(message<net::Touched>(Json::parse(a[0].get<std::string>())));
        } else if (kind == "weather") {
            const Json lobby{{"type", "lobby"},
                             {"lobby",
                              {{"hostId", "h"},
                               {"players", Json::array({{{"peerId", "h"}, {"name", "x"}}})},
                               {"settings", Json::object()},
                               {"weather", Json::parse(a[0].get<std::string>())}}}};
            room_.setWeather(message<net::Lobby>(lobby).weather);
        } else if (kind == "computer out") {
            room_.setComputerOut(a[0].get<std::string>());
        } else if (kind == "computer laps") {
            room_.setComputerLaps(a[0].get<std::string>(), a[1].get<std::map<std::string, double>>());
        } else if (kind == "leave race") {
            room_.leaveRace();
        } else if (kind == "ask") {
            room_.askForRecord(a[0], a[1]);
        } else if (kind == "order") {
            room_.sendOrder(a[0], message<net::Directed>(Json{{"type", "director"},
                                                              {"id", "r"},
                                                              {"peer", "p"},
                                                              {"action", {{"kind", "drive_through"}}}})
                                      .order);
        } else if (kind == "flag") {
            room_.askForFlag(
                message<net::FlagAsked>(
                    Json{{"type", "race_flag"}, {"id", "r"}, {"flag", {{"kind", "fcy"}, {"limitKmh", 60}}}})
                    .flag);
        } else if (kind == "breach") {
            room_.reportBreach(a[0], a[1].get<std::string>());
        }
        return {};
    }

    const Json& words_;
    lcd::test::MadeUpWire wire_;
    net::RoomConnection connection_;
    Json draws_ = Json::array();
    std::size_t draw_ = 0;
    net::Room room_;
    net::CarInfoMemory memory_;
    bool lobbyChanged_ = true;
    int lobbyWord_ = -2;
};

} // namespace

TEST_CASE("rooms go as the web version's do, whoever comes, goes, watches, races and cheats") {
    std::size_t events = 0;
    for (const Json& play : reference().at("plays")) {
        const std::string name = play.at("name");
        for (const Json& one : play.at("players")) {
            const std::string peer = one.at("peer");
            Player player(peer, play.at("words"));
            std::size_t step = 0;
            for (const Json& event : one.at("log")) {
                const std::string wrong = player.goThrough(event);
                if (!wrong.empty()) {
                    FAIL_CHECK(name << ", " << peer << ", " << step << " at " << event[0].dump() << ", "
                                    << event[1].dump() << " " << event[2].dump().substr(0, 300) << "\n   "
                                    << wrong);
                    break;
                }
                step++;
                events++;
            }
        }
    }
    MESSAGE(events << " things heard and done");
    CHECK(events > 10000);
}

namespace {

class RelayedWire final : public lcd::test::MadeUpWire {
public:
    bool isRelayed(const std::string&) const override { return relayed; }
    bool relayed = false;
};

/// A host whose guest `peer_1` is linked and known, or the guest's side of the same
struct Seat {
    explicit Seat(bool hosts, const std::string& peer)
        : connection(wire, {"h", "g"}, "wss://a/api", [] { return 0.5; }),
          room(wire, connection, peer, 5, [] { return 0.5; }),
          link(hosts ? "room_guest_0123456789ab" : "room_host") {
        room.setDriver({"Ann Lee", "LEE", "#112233"}, "lc26", "test_pad", {});
        if (hosts)
            room.host("ABC", "");
        else
            room.join("ABC", "");
        wire.server(R"({"t":"welcome","iceServers":[]})");
        room.hear(now);
        wire.server(hosts
                        ? R"({"t":"signal","from":"0123456789ab","data":{"sdp":{"type":"offer","sdp":"x"}}})"
                        : R"({"t":"signal","data":{"sdp":{"type":"answer","sdp":"x"}}})");
        wire.link(link);
        room.hear(now);
        room.news();
    }
    void hears(const net::Message& message, const std::string& from) {
        wire.say(net::wire::PeerText{link, net::writeEnvelope({message, from, {}})});
        room.hear(now);
    }
    net::Hello hello() const {
        net::Hello out;
        out.name = "Bob";
        out.vehicle = "lc26";
        out.track = "test_pad";
        out.protocol = net::kProtocol;
        out.physics = 5;
        out.knowsTimedRaces = true;
        return out;
    }
    /// How many cars went out in ten seconds of 60 pictures each
    std::size_t carsSent(const net::CarPacket& own) {
        wire.cars.clear();
        for (int i = 0; i < 600; i++)
            room.frame(now += 1000.0 / 60.0, &own);
        return wire.cars.size();
    }

    double now = 1000.0;
    RelayedWire wire;
    net::RoomConnection connection;
    net::Room room;
    std::string link;
};

net::CarPacket car(const std::string& vehicle) {
    net::CarPacket out;
    out.info.code = "LEE";
    out.info.colour = "#112233";
    out.info.vehicle = vehicle;
    out.speedKmh = 100.0;
    return out;
}

} // namespace

TEST_CASE("a guest that is let go is told why, and then its link is cut") {
    Seat host(true, "peer_0");
    host.hears(host.hello(), "peer_1");
    REQUIRE(host.room.lobby()->players.size() == 2);
    CHECK_FALSE(host.room.removePlayer("peer_7"));
    host.wire.messages.clear();
    CHECK(host.room.removePlayer("peer_1"));
    CHECK(host.room.lobby()->players.size() == 1);
    REQUIRE(host.wire.messages.size() == 1);
    CHECK(Json::parse(host.wire.messages[0].second).at("ctl") ==
          Json{{"type", "refuse"}, {"reason", "kicked"}});
    CHECK(Json::parse(host.wire.said.back()) == Json{{"t", "kick"}, {"peerId", "peer_1"}});
    // Nothing it says counts any more, and nobody talks to it
    host.hears(host.hello(), "peer_1");
    CHECK(host.room.lobby()->players.size() == 1);
    CHECK(host.wire.messages.size() == 1);
    host.now += 1499.0;
    host.room.hear(host.now);
    CHECK(host.wire.dropped.empty());
    host.now += 1.0;
    host.room.hear(host.now);
    CHECK(host.wire.dropped == std::vector<std::string>{host.link});
}

TEST_CASE("a room's settings are its host's, also for a guest") {
    net::RoomSettings own;
    own.track = "test_pad";
    own.laps = 33;
    own.collisions = net::Collisions::On;
    Seat guest(false, "peer_1");
    guest.room.settle(own);
    net::Lobby lobby;
    lobby.host = "peer_0";
    lobby.protocol = net::kProtocol;
    lobby.physics = 5;
    lobby.settings.track = "monza";
    lobby.settings.laps = 12;
    lobby.settings.collisions = net::Collisions::Off;
    lobby.players.resize(2);
    lobby.players[0].peer = "peer_0";
    lobby.players[1].peer = "peer_1";
    guest.hears(lobby, "peer_0");
    REQUIRE(guest.room.lobby());
    CHECK(guest.room.lobbySettings().track == "monza");
    CHECK(guest.room.lobbySettings().laps == 12);
    CHECK(guest.room.lobbySettings().collisions == net::Collisions::Off);
    Seat host(true, "peer_0");
    host.room.settle(own);
    CHECK(host.room.lobbySettings().laps == 33);
    CHECK(host.room.lobbySettings().track == "test_pad");
}

TEST_CASE("a guest told to go is out of the room, and knows it") {
    Seat guest(false, "peer_1");
    guest.hears(net::Refused{net::Refused::Why::Kicked, {}, {}}, "peer_0");
    CHECK(guest.room.status().words == net::ConnectionStatus::Words::Kicked);
    CHECK_FALSE(guest.room.lobby());
    const auto news = guest.room.news();
    CHECK(std::ranges::count_if(
              news, [](const auto& one) { return std::holds_alternative<said::Removed>(one); }) == 1);

    Seat old(false, "peer_1");
    old.hears(net::Refused{net::Refused::Why::Version, {}, {}}, "peer_0");
    CHECK(old.room.status().words == net::ConnectionStatus::Words::OtherVersion);
}

TEST_CASE("a guest's car goes by a relay a third as often") {
    Seat guest(false, "peer_1");
    CHECK(guest.carsSent(car("lc26")) == doctest::Approx(600).epsilon(0.01));
    guest.wire.relayed = true;
    CHECK(guest.carsSent(car("lc26")) == doctest::Approx(200).epsilon(0.01));
    guest.room.setPace(10.0);
    CHECK(guest.carsSent(car("lc26")) == doctest::Approx(100).epsilon(0.01));
}

TEST_CASE("a car that stands or has finished is told of twice a second by a server") {
    Seat guest(false, "peer_1");
    guest.wire.server(R"({"t":"relay","mode":"server"})");
    guest.room.hear(guest.now);
    const auto sent = [&](const net::CarPacket& own) {
        guest.wire.states.clear();
        CHECK(guest.carsSent(own) == 0);
        return guest.wire.states.size();
    };
    net::CarPacket own = car("lc26");
    CHECK(sent(own) == doctest::Approx(200).epsilon(0.01));
    own.speedKmh = 0.49;
    own.throttle = own.brake = 0.049;
    own.steering = 0.019;
    // Two seconds as ever, then eight of rest
    CHECK(sent(own) == doctest::Approx(40 + 16).epsilon(0.05));
    for (double net::CarPacket::* const input : {&net::CarPacket::speedKmh, &net::CarPacket::throttle,
                                                 &net::CarPacket::brake, &net::CarPacket::steering}) {
        net::CarPacket moved = own;
        moved.*input = input == &net::CarPacket::speedKmh   ? 0.5
                       : input == &net::CarPacket::steering ? -0.02
                                                            : 0.05;
        // (It may take until the slow one that was next)
        CHECK(sent(moved) == doctest::Approx(200).epsilon(0.07));
    }
    own.speedKmh = 100.0;
    own.info.race = net::RaceProgress{};
    own.info.race->finish = 90.0;
    CHECK(sent(own) == doctest::Approx(20).epsilon(0.06));
}

TEST_CASE("a guest that floods the room is heard no more for the rest of the second") {
    Seat host(true, "peer_0");
    host.hears(host.hello(), "peer_1");
    std::size_t told = 0;
    host.room.setListener([&](const net::CarPacket&, double) { told++; });
    net::CarPacket theirs = car("lc26");
    theirs.peer = "peer_1";
    const auto flood = [&] {
        told = 0;
        for (int i = 0; i < 200; i++) {
            theirs.at += 1.0;
            theirs.number++;
            host.wire.say(net::wire::PeerBytes{host.link, net::encodePacket(theirs, true)});
        }
        host.room.hear(host.now);
        return told;
    };
    CHECK(flood() == 90);
    host.now += 999.0;
    CHECK(flood() == 0);
    host.now += 1.0;
    CHECK(flood() == 90);
}

TEST_CASE("a host passes cars on by a relay a third as often") {
    Seat host(true, "peer_0");
    CHECK(host.carsSent(car("lc26")) == doctest::Approx(600).epsilon(0.01));
    host.wire.relayed = true;
    // (At 60 pictures a second every third)
    CHECK(host.carsSent(car("lc26")) == doctest::Approx(200).epsilon(0.02));
}

TEST_CASE("each packet of a human's car is told with the host's time") {
    Seat host(true, "peer_0");
    std::vector<std::pair<std::string, double>> told;
    host.room.setListener(
        [&](const net::CarPacket& packet, double at) { told.emplace_back(packet.peer, at); });
    net::CarPacket theirs = car("lc26");
    theirs.peer = "peer_1";
    theirs.at = 77.0;
    host.now = 5000.0;
    host.wire.say(net::wire::PeerBytes{host.link, net::encodePacket(theirs, true)});
    host.room.hear(host.now);
    CHECK(told == std::vector<std::pair<std::string, double>>{{"peer_1", 5000.0}});
}

TEST_CASE("what a host's room starts with is read with care") {
    using net::Room;
    for (const char* bad : {"", "[]", "7", "{}", R"({"settings":[]})", R"({"settings":7})", "{"})
        CHECK_FALSE_MESSAGE(Room::readKept(bad), bad);
    const auto usual = Room::readKept(R"({"settings":{"laps":"x","collisions":"x","carClass":7}})");
    REQUIRE(usual);
    CHECK(usual->settings.laps == 5);
    CHECK(usual->settings.collisions == net::Collisions::GhostFirstLap);
    CHECK(usual->settings.carClass == "any");
    CHECK_FALSE(usual->startChosen);
    const auto stops = Room::readKept(
        R"({"settings":{"laps":9,"trackId":"monza","vehicle":"lc26","rules":{"pitStops":2}},"startPicked":true})");
    REQUIRE(stops);
    CHECK(stops->startChosen);
    CHECK(stops->settings.laps == 9);
    CHECK(stops->settings.rules->pitStops == 2);
    // And comes back as it was written
    const auto again = Room::readKept(Room::writeKept(stops->settings, true));
    REQUIRE(again);
    CHECK(net::writeSettings(again->settings) ==
          net::writeSettings(Room::readKept(R"({"settings":{"laps":9,"rules":{"pitStops":2}}})")->settings));
}

TEST_CASE("a driver's id is one that rooms take") {
    double x = 0.0;
    const std::string peer = net::Room::newPeer([&] { return x += 0.123456789; });
    CHECK(net::isPeerId(peer));
    CHECK(peer.size() == 12);
    CHECK(peer != net::Room::newPeer([&] { return x += 0.123456789; }));
}

TEST_CASE("a room made by hand opens without a server") {
    lcd::test::MadeUpWire wire;
    net::RoomConnection connection(wire, {"h", "g"}, "", [] { return 0.5; });
    net::Room room(wire, connection, "peer_0", 5, [] { return 0.5; });
    room.offerByHand();
    REQUIRE(room.lobby());
    CHECK(room.isHost());
    CHECK(room.lobby()->players.size() == 1);
    REQUIRE(wire.offers.size() == 1);
    wire.descriptions[wire.offers[0]] = {"offer", "ours"};
    wire.say(net::wire::Gathered{wire.offers[0]});
    room.hear(1.0);
    std::string token;
    for (const net::RoomNews& one : room.news())
        if (const auto* made = std::get_if<said::Token>(&one))
            token = made->text;
    CHECK_FALSE(token.empty());
    room.leave();
    CHECK_FALSE(room.isHost());
    CHECK_FALSE(room.lobby());

    // The other player's side
    lcd::test::MadeUpWire theirs;
    net::RoomConnection other(theirs, {"h", "g"}, "", [] { return 0.5; });
    net::Room guest(theirs, other, "peer_1", 5, [] { return 0.5; });
    guest.offerByHand();
    guest.answerByHand(token);
    CHECK_FALSE(guest.isHost());
    CHECK(theirs.answers.size() == 1);
}

namespace {

template <class T> int count(const std::vector<net::RoomNews>& all) {
    return static_cast<int>(
        std::ranges::count_if(all, [](const auto& one) { return std::holds_alternative<T>(one); }));
}

/// What a host at `peer` tells
net::Lobby lobbyOf(const std::string& peer, const std::optional<net::RaceStart>& race) {
    net::Lobby out;
    out.host = peer;
    net::RoomPlayer first;
    first.peer = peer;
    first.host = true;
    out.players = {first};
    out.settings.track = "test_pad";
    out.race = race;
    out.protocol = net::kProtocol;
    out.physics = 5;
    return out;
}
net::RaceStart raceCalled(const std::string& id) {
    net::RaceStart out;
    out.id = id;
    out.lightsAt = 50'000.0;
    out.laps = 5;
    out.track = "test_pad";
    out.grid = {"peer_0", "peer_1"};
    return out;
}
/// A guest in a race of `peer_0`'s
void inRace(Seat& guest) {
    guest.hears(lobbyOf("peer_0", {}), "peer_0");
    guest.hears(net::Pong{guest.now - 20.0, 9000.0}, "peer_0");
    guest.hears(lobbyOf("peer_0", raceCalled("race1")), "peer_0");
    REQUIRE(guest.room.race());
    CHECK(guest.room.hostTime(guest.now) == 9010.0);
    guest.room.news();
}

} // namespace

TEST_CASE("whoever turns host or leaves drops the race they followed") {
    Seat host(false, "peer_1");
    inRace(host);
    host.room.host("ABC", "");
    CHECK_FALSE(host.room.race());
    CHECK(count<said::RaceEnded>(host.room.news()) == 1);
    CHECK(host.room.hostTime(5.0) == 5.0);
    CHECK(host.room.lobby()->players.size() == 1);

    Seat gone(false, "peer_1");
    inRace(gone);
    gone.room.leave();
    CHECK_FALSE(gone.room.race());
    CHECK_FALSE(gone.room.lobby());
    CHECK_FALSE(gone.room.knowsClock());
    const auto news = gone.room.news();
    CHECK(count<said::RaceEnded>(news) == 1);
    CHECK(count<said::LobbyChanged>(news) >= 1);
}

TEST_CASE("another host is believed only once the first has been silent, and by a clock of its own") {
    Seat guest(false, "peer_1");
    inRace(guest);
    guest.now += 7999.0;
    guest.hears(lobbyOf("peer_9", raceCalled("race2")), "peer_9");
    CHECK(guest.room.hostPeer() == "peer_0");
    guest.now += 1.0;
    guest.hears(lobbyOf("peer_9", raceCalled("race2")), "peer_9");
    CHECK(guest.room.hostPeer() == "peer_9");
    CHECK(count<said::RaceEnded>(guest.room.news()) == 1);
    CHECK_FALSE(guest.room.race());
    CHECK_FALSE(guest.room.knowsClock());
    guest.hears(net::Pong{guest.now - 20.0, 100.0}, "peer_9");
    REQUIRE(guest.room.race());
    CHECK(guest.room.race()->id == "race2");
}

TEST_CASE("a server that sends somebody away ends the room for them") {
    Seat guest(false, "peer_1");
    inRace(guest);
    guest.wire.server(R"({"t":"kicked"})");
    guest.room.hear(guest.now);
    CHECK_FALSE(guest.room.lobby());
    CHECK(count<said::Removed>(guest.room.news()) == 1);
}

TEST_CASE("a grid takes no more cars than the circuit") {
    Seat host(true, "peer_0");
    host.room.setSeats([](const std::string&) { return 1; });
    host.hears(host.hello(), "peer_1");
    host.room.startRace();
    REQUIRE(host.room.race());
    CHECK(host.room.race()->grid.size() == 1);
}

TEST_CASE("a race director may ask for a flag, and nobody else") {
    Seat host(true, "peer_0");
    host.hears(host.hello(), "peer_1");
    host.room.startRace();
    host.room.news();
    const net::FlagAsked asked{host.room.race()->id, {}};
    host.hears(asked, "peer_1");
    CHECK(count<said::FlagWanted>(host.room.news()) == 0);
    CHECK(host.room.setDirector("peer_1", true));
    host.hears(asked, "peer_1");
    CHECK(count<said::FlagWanted>(host.room.news()) == 1);
    host.hears(net::FlagAsked{"another", {}}, "peer_1");
    CHECK(count<said::FlagWanted>(host.room.news()) == 0);

    // The last race's flag isn't the next one's
    net::RaceFlagShown flag;
    flag.race = host.room.race()->id;
    host.room.setFlag(flag);
    CHECK(host.room.lobby()->flag);
    host.room.restart({});
    CHECK_FALSE(host.room.lobby()->flag);
}

TEST_CASE("a guest who directs asks the host") {
    Seat guest(false, "peer_1");
    inRace(guest);
    CHECK_FALSE(guest.room.askForFlag({}));
    net::Lobby lobby = lobbyOf("peer_0", raceCalled("race1"));
    net::RoomPlayer me;
    me.peer = "peer_1";
    me.director = true;
    lobby.players.push_back(me);
    guest.hears(lobby, "peer_0");
    guest.wire.messages.clear();
    CHECK(guest.room.askForFlag({}));
    REQUIRE(guest.wire.messages.size() == 1);
    CHECK(Json::parse(guest.wire.messages[0].second).at("ctl").at("type") == "race_flag");
}

TEST_CASE("a race over a time isn't for a version that knows none") {
    Seat host(true, "peer_0");
    host.hears(host.hello(), "peer_1");
    net::Hello old = host.hello();
    old.knowsTimedRaces = false;
    host.hears(old, "peer_1");
    CHECK(host.room.lobby()->players.size() == 2);
    net::RoomSettings settings = host.room.settings();
    settings.raceMinutes = 10;
    host.room.settle(settings);
    CHECK(host.room.lobby()->players.size() == 1);
    CHECK(Json::parse(host.wire.messages.back().second).at("ctl").at("reason") == "version");
}

TEST_CASE("a server's cars keep their names between the packets that carry them") {
    Seat guest(false, "peer_1");
    inRace(guest);
    net::CarPacket theirs = car("lc26");
    theirs.peer = "peer_0";
    theirs.info.name = "Bob";
    for (int i = 0; i < 4; i++) {
        theirs.at = 100.0 * i;
        theirs.number = static_cast<std::uint32_t>(i);
        guest.wire.say(net::wire::SocketBytes{net::encodePacket(theirs, i == 0)});
        guest.now += 100.0;
        guest.room.frame(guest.now, nullptr);
    }
    REQUIRE(guest.room.cars().car("peer_0") != nullptr);
    CHECK(guest.room.cars().car("peer_0")->info.name == "Bob");
}

TEST_CASE("a computer's cars go with the race") {
    Seat guest(false, "peer_1");
    guest.hears(lobbyOf("peer_0", {}), "peer_0");
    guest.hears(net::Pong{guest.now - 20.0, 9000.0}, "peer_0");
    net::Lobby lobby = lobbyOf("peer_0", raceCalled("race1"));
    net::RoomDriver one;
    one.id = "bot_1";
    one.name = "Bot";
    one.vehicle = "lc26";
    lobby.computerDrivers = {one};
    guest.hears(lobby, "peer_0");
    net::CarPacket theirs = car("lc26");
    const auto comes = [&](const std::string& id) {
        theirs.peer = id;
        theirs.at += 50.0;
        theirs.number++;
        guest.wire.say(net::wire::PeerBytes{guest.link, net::encodePacket(theirs, true)});
        guest.now += 50.0;
        guest.room.frame(guest.now, nullptr);
    };
    comes("bot_2");
    CHECK(guest.room.cars().empty());
    comes("bot_1");
    CHECK(guest.room.cars().car("bot_1") != nullptr);
    CHECK(guest.room.quality().empty());
    guest.hears(net::Abort{"race1"}, "peer_0");
    guest.room.frame(guest.now += 16.0, nullptr);
    CHECK(guest.room.cars().empty());
}
