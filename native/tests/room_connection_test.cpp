#include "made_up_wire.hpp"
#include "net/room_code.hpp"
#include "net/room_connection.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

// A room's connection with a network and a clock of the test's; over the real network: rtc_wire_test.cpp

namespace {

namespace net = lcd::net;
namespace news = net::news;
using Json = nlohmann::json;
using net::ConnectionStatus;
using State = ConnectionStatus::State;
using Words = ConnectionStatus::Words;
using Link = net::wire::LinkState::State;

const std::string kGuest = "0123456789ab";
const std::string kGuestLink = "room_guest_" + kGuest;

struct Player {
    explicit Player(const std::string& server = "wss://a/api")
        : room(wire, {"hosttoken", "guesttoken"}, server,
               [this] { return chance = chance > 0.9 ? 0.0 : chance + 0.07; }) {
        room.step(now);
    }

    /// So many ms later
    std::vector<net::ConnectionNews> after(double ms) {
        now += ms;
        return room.step(now);
    }
    State state() const { return room.status().state; }
    Words words() const { return room.status().words; }
    Json lastSaid() const { return Json::parse(wire.said.back()); }

    double chance = 0.0;
    double now = 1000.0;
    lcd::test::MadeUpWire wire;
    net::RoomConnection room;
};

template <class T> int count(const std::vector<net::ConnectionNews>& all) {
    return static_cast<int>(
        std::ranges::count_if(all, [](const auto& one) { return std::holds_alternative<T>(one); }));
}

/// A host whose room is open
Player& opened(Player& host, const std::string& password = "") {
    host.room.host("ABC", password);
    host.wire.server(password.empty() ? R"({"t":"welcome","iceServers":[]})"
                                      : R"({"t":"welcome","iceServers":[],"locked":true})");
    host.after(1);
    return host;
}
/// A guest linked to the host
Player& joined(Player& guest) {
    guest.room.join("ABC", "");
    guest.wire.server(R"({"t":"welcome","id":"x","iceServers":[]})");
    guest.after(1);
    guest.wire.server(R"({"t":"signal","data":{"sdp":{"type":"answer","sdp":"theirs"}}})");
    guest.wire.link("room_host");
    guest.after(1);
    return guest;
}

} // namespace

TEST_CASE("codes, passwords and addresses are the web version's") {
    std::ifstream in(LCD_REPOSITORY "/native/tests/room_code_reference.json");
    REQUIRE(in);
    const Json all = Json::parse(in);
    for (const Json& one : all.at("codes")) {
        CAPTURE(one.dump());
        CHECK(net::roomCode(one[0].get<std::string>()) == one[1].get<std::string>());
        CHECK(net::isRoomCode(one[1].get<std::string>()) == one[2].get<bool>());
    }
    for (const Json& one : all.at("keys")) {
        CAPTURE(one.dump());
        const auto key = net::roomKey(one[0].get<std::string>(), one[1].get<std::string>());
        CHECK((key ? Json(*key) : Json()) == one[2]);
    }
    for (const Json& one : all.at("addresses")) {
        CAPTURE(one.dump());
        CHECK(net::socketBase(one[0].get<std::string>()) == one[1].get<std::string>());
    }
    double chance = 0.999999;
    CHECK(net::newRoomCode([&] { return chance; }) == "999999");
    chance = 0.0;
    CHECK(net::newRoomCode([&] { return chance; }) == "AAAAAA");
}

TEST_CASE("base64 there and back, whatever the length") {
    CHECK(net::base64("") == "");
    CHECK(net::base64("a") == "YQ==");
    CHECK(net::base64("ab") == "YWI=");
    CHECK(net::base64("abc") == "YWJj");
    std::string bytes;
    for (int i = 0; i < 300; i++) {
        CHECK(net::fromBase64(net::base64(bytes)) == bytes);
        bytes += static_cast<char>(i * 7);
    }
    CHECK(net::fromBase64(" YW\nI=\r\n") == "ab");
    CHECK(net::fromBase64("YWI") == "ab");
    for (const char* bad : {"Y", "YW=I", "Y===", "a-b_", "é"})
        CHECK_FALSE_MESSAGE(net::fromBase64(bad).has_value(), bad);
}

TEST_CASE("a host opens its room and answers those who come") {
    Player host;
    CHECK(host.room.host("abc", "").size() == 3);
    CHECK(host.wire.opened ==
          std::vector<std::string>{"wss://a/api/rooms/ABC?role=host&token=hosttoken&v=7"});
    CHECK(host.words() == Words::Opening);
    host.wire.server(
        R"({"t":"welcome","iceServers":[{"urls":["turn:r.example","x:1"],"username":"u","credential":"p"},{"urls":"stun:s"},{"urls":"http://no"},7]})");
    CHECK(count<news::Welcomed>(host.after(1)) == 1);
    CHECK(host.words() == Words::Open);
    CHECK(host.state() == State::Connecting);
    host.room.introduce("peer_a", "lc26");
    CHECK(host.lastSaid() == Json{{"t", "join"}, {"peerId", "peer_a"}, {"vehicle", "lc26"}});

    host.wire.server(R"({"t":"signal","from":")" + kGuest +
                     R"(","data":{"sdp":{"type":"offer","sdp":"theirs"}}})");
    host.wire.server(R"({"t":"signal","from":")" + kGuest +
                     R"(","data":{"candidate":{"candidate":"way","sdpMid":"1"}}})");
    host.after(1);
    CHECK(host.wire.answers == std::vector<std::pair<std::string, std::string>>{{kGuestLink, "theirs"}});
    CHECK(host.wire.candidates == std::vector<std::pair<std::string, std::string>>{{kGuestLink, "way|1"}});
    // Two of everybody's, the server's two that are any, and the player's own is none yet
    REQUIRE(host.wire.lastIce.size() == 4);
    CHECK(host.wire.lastIce[2].addresses == std::vector<std::string>{"turn:r.example"});
    CHECK(host.wire.lastIce[2].user == "u");
    CHECK(host.wire.lastIce[2].password == "p");
    CHECK(host.wire.lastIce[3].addresses == std::vector<std::string>{"stun:s"});

    host.wire.say(net::wire::Described{kGuestLink, {"answer", "ours"}});
    host.after(1);
    CHECK(host.lastSaid() ==
          Json{{"t", "signal"}, {"to", kGuest}, {"data", {{"sdp", {{"type", "answer"}, {"sdp", "ours"}}}}}});
    host.wire.say(net::wire::Found{kGuestLink, {"mine", "0"}});
    host.after(1);
    CHECK(host.lastSaid() ==
          Json{{"t", "signal"},
               {"to", kGuest},
               {"data", {{"candidate", {{"candidate", "mine"}, {"sdpMid", "0"}, {"sdpMLineIndex", 0}}}}}});

    host.wire.link(kGuestLink);
    const auto linked = host.after(1);
    CHECK(count<news::Linked>(linked) == 1);
    CHECK(host.words() == Words::Connected);
    CHECK(host.room.links() == std::vector<std::string>{kGuestLink});
    CHECK(net::wordsOf(host.room.status()) == "Connected to 1 player");
    // Nobody the server doesn't know, and nothing it can't mean
    const std::size_t before = host.wire.answers.size();
    for (const char* bad :
         {R"({"t":"signal","from":"x","data":{"sdp":{"type":"offer","sdp":"s"}}})",
          R"({"t":"signal","from":"0123456789zz","data":{"sdp":{"type":"offer","sdp":"s"}}})",
          R"({"t":"signal","from":"0123456789cc","data":{"sdp":{"type":"answer","sdp":"s"}}})",
          R"({"t":"signal","from":"0123456789cc","data":{"candidate":{"candidate":"c"}}})", "[1]", "nothing",
          R"({"t":7})"})
        host.wire.server(bad);
    CHECK(host.after(1).empty());
    CHECK(host.wire.answers.size() == before);
    CHECK(host.wire.candidates.size() == 1);
}

TEST_CASE("a guest finds the host, or is told why not") {
    Player guest;
    guest.room.join(" lc-abc ", "", true);
    CHECK(guest.wire.opened.back() == "wss://a/api/rooms/ABC?role=guest&token=guesttoken&v=7&watch=1");
    guest.wire.server(
        R"({"t":"welcome","id":"x","iceServers":[],"settings":{"trackId":"test_pad","laps":3}})");
    const auto in = guest.after(1);
    for (const auto& one : in)
        if (const auto* welcomed = std::get_if<news::Welcomed>(&one)) {
            REQUIRE(welcomed->settings);
            CHECK(welcomed->settings->laps == 3);
        }
    CHECK(guest.wire.offers == std::vector<std::string>{"room_host"});
    guest.wire.say(net::wire::Described{"room_host", {"offer", "ours"}});
    guest.after(1);
    CHECK(guest.lastSaid() ==
          Json{{"t", "signal"}, {"data", {{"sdp", {{"type", "offer"}, {"sdp", "ours"}}}}}});

    // Nobody answers
    guest.after(14'990);
    CHECK(guest.state() == State::Connecting);
    guest.after(10);
    CHECK(guest.state() == State::Failed);
    CHECK(guest.words() == Words::NotFound);
    CHECK_FALSE(guest.wire.open);
    CHECK(guest.wire.links.empty());

    const auto refused = [](const std::string& why) {
        Player one;
        one.room.join("ABC", "secret");
        one.wire.server(why);
        one.wire.say(net::wire::SocketClosed{});
        one.after(1);
        CHECK(one.state() == State::Failed);
        return one.words();
    };
    CHECK(refused(R"({"t":"nohost"})") == Words::NotFound);
    CHECK(refused(R"({"t":"full"})") == Words::Full);
    CHECK(refused(R"({"t":"password","wrong":false})") == Words::PasswordNeeded);
    CHECK(refused(R"({"t":"password","wrong":true})") == Words::PasswordWrong);
    CHECK(refused(R"({"t":"kicked"})") == Words::Kicked);
    CHECK(refused("pong") == Words::Unreachable);

    Player without("");
    without.room.join("ABC", "");
    CHECK(without.words() == Words::NoServer);
    CHECK(without.room.host("ABC", "").empty());
    CHECK(without.wire.opened.empty());
}

TEST_CASE("a password goes to the server as its key alone, and one that knows none is no use") {
    Player host;
    opened(host, "secret");
    CHECK(host.wire.opened.back().ends_with("&key=" + *net::roomKey("ABC", "secret")));
    CHECK(host.words() == Words::Open);
    host.room.host("ABC", "secret");
    host.wire.server(R"({"t":"welcome","iceServers":[]})");
    host.after(1);
    CHECK(host.words() == Words::OldServer);
    CHECK_FALSE(host.wire.open);
}

TEST_CASE("a lost server is tried again, later and later") {
    Player host;
    // Never there at all: not tried again
    host.room.host("ABC", "");
    host.wire.say(net::wire::SocketClosed{});
    host.after(1);
    CHECK(host.words() == Words::Unreachable);
    host.after(60'000);
    CHECK(host.wire.opened.size() == 1);

    opened(host);
    std::size_t tries = host.wire.opened.size();
    for (const double pause : {1000.0, 3000.0, 5000.0, 10'000.0, 10'000.0}) {
        host.wire.say(net::wire::SocketClosed{});
        host.after(1);
        CHECK(host.words() == Words::Reopening);
        host.after(pause - 1);
        CHECK(host.wire.opened.size() == tries);
        host.after(1);
        CHECK(host.wire.opened.size() == ++tries);
    }
    host.wire.server(R"({"t":"welcome","iceServers":[]})");
    host.after(1);
    CHECK(host.words() == Words::Open);
    // And from the beginning
    host.wire.say(net::wire::SocketClosed{});
    host.after(1);
    host.after(1000);
    CHECK(host.wire.opened.size() == ++tries);
    host.room.leave();
    host.after(20'000);
    CHECK(host.wire.opened.size() == tries);
    CHECK(host.state() == State::Idle);
}

TEST_CASE("a guest keeps its link while the server is away") {
    Player guest;
    joined(guest);
    CHECK(guest.words() == Words::Connected);
    guest.wire.say(net::wire::SocketClosed{});
    guest.after(1);
    CHECK(guest.words() == Words::Connected);
    guest.after(1000);
    CHECK(guest.wire.opened.size() == 2);
    // The host's own socket isn't back yet: once more
    guest.wire.server(R"({"t":"nohost"})");
    guest.after(1);
    CHECK(guest.words() == Words::Connected);
    guest.after(3000);
    CHECK(guest.wire.opened.size() == 3);
    guest.wire.server(R"({"t":"welcome","id":"y","iceServers":[]})");
    guest.after(1);
    CHECK(guest.wire.offers.size() == 1);
    guest.after(20'000);
    CHECK(guest.words() == Words::Connected);
    // The host itself gone: the end
    guest.wire.say(net::wire::StatesClosed{"room_host"});
    CHECK(count<news::Unlinked>(guest.after(1)) == 1);
    CHECK(guest.words() == Words::LostHost);
    CHECK_FALSE(guest.wire.open);
}

TEST_CASE("a link that is cut off gets five seconds") {
    Player host;
    opened(host);
    host.wire.server(R"({"t":"signal","from":")" + kGuest +
                     R"(","data":{"sdp":{"type":"offer","sdp":"theirs"}}})");
    host.after(1);
    host.wire.link(kGuestLink);
    host.after(1);
    host.wire.state(kGuestLink, Link::Disconnected);
    host.after(1);
    host.after(4900);
    host.wire.state(kGuestLink, Link::Connected);
    host.after(50);
    host.after(1000);
    CHECK(host.room.status().links == 1);
    host.wire.state(kGuestLink, Link::Disconnected);
    host.after(1);
    host.wire.state(kGuestLink, Link::Disconnected);
    host.after(4000);
    CHECK(host.room.status().links == 1);
    CHECK(count<news::Unlinked>(host.after(1000)) == 1);
    CHECK(host.room.status().links == 0);
    CHECK(host.words() == Words::Open);
    CHECK(host.wire.dropped == std::vector<std::string>{kGuestLink});

    // One that never came about: a network that lets nobody through
    host.wire.server(R"({"t":"signal","from":")" + kGuest +
                     R"(","data":{"sdp":{"type":"offer","sdp":"theirs"}}})");
    host.after(1);
    host.wire.state(kGuestLink, Link::Failed);
    host.after(1);
    CHECK(host.words() == Words::PeerBlocked);
    host.room.setOwnRelay(net::IceServer{{"turn:mine"}, "a", "b"});
    host.wire.server(R"({"t":"signal","from":")" + kGuest +
                     R"(","data":{"sdp":{"type":"offer","sdp":"theirs"}}})");
    host.after(1);
    CHECK(host.wire.lastIce.back().addresses[0] == "turn:mine");
    host.wire.state(kGuestLink, Link::Failed);
    host.after(1);
    CHECK(host.words() == Words::PeerFailed);
}

TEST_CASE("a guest's offer anew takes its old link's place") {
    Player host;
    opened(host);
    const std::string offer =
        R"({"t":"signal","from":")" + kGuest + R"(","data":{"sdp":{"type":"offer","sdp":"theirs"}}})";
    host.wire.server(offer);
    host.after(1);
    host.wire.link(kGuestLink);
    host.after(1);
    host.wire.server(offer);
    CHECK(count<news::Unlinked>(host.after(1)) == 1);
    CHECK(host.room.status().links == 0);
    host.wire.link(kGuestLink);
    host.after(1);
    CHECK(host.room.status().links == 1);
    host.room.drop(kGuestLink);
    CHECK(host.room.status().links == 0);
}

TEST_CASE("the server is told who comes, once more if it still has the last one") {
    Player guest;
    joined(guest);
    guest.room.introduce("peer_b", std::nullopt);
    const std::string introduction = guest.wire.said.back();
    CHECK(introduction == R"({"t":"join","peerId":"peer_b"})");
    const std::size_t said = guest.wire.said.size();
    guest.wire.server(R"({"t":"error","code":"peer_id_taken"})");
    guest.after(1);
    guest.after(48);
    CHECK(guest.wire.said.size() == said);
    guest.after(2);
    REQUIRE(guest.wire.said.size() == said + 1);
    CHECK(guest.wire.said.back() == introduction);
    guest.wire.server(R"({"t":"error","code":"peer_id_taken"})");
    guest.after(1);
    CHECK(guest.words() == Words::InItAlready);

    Player host;
    opened(host);
    host.wire.server(R"({"t":"error","code":"peer_id_taken"})");
    host.wire.server(R"({"t":"error","code":"peer_id_taken"})");
    host.after(1);
    CHECK(host.words() == Words::HostedAlready);
    opened(host);
    host.wire.server(R"({"t":"taken"})");
    host.after(1);
    CHECK(host.words() == Words::OpenElsewhere);
}

TEST_CASE("what the server says of the room is handed on, and it is kept awake") {
    Player host;
    opened(host);
    host.wire.server(R"({"t":"phase","phase":"racing"})");
    host.wire.server(R"({"t":"error","code":"car_class_mismatch"})");
    host.wire.server(R"({"ctl":{"type":"ping","t0":1},"from":"peer_b"})");
    host.wire.say(net::wire::SocketBytes{{1, 2, 3}});
    host.wire.say(net::wire::SocketBytes{std::vector<std::uint8_t>(12 * 1024 + 1)});
    const auto all = host.after(1);
    CHECK(count<news::ServerSaid>(all) == 2);
    CHECK(count<news::ServerStates>(all) == 1);
    REQUIRE(count<news::Message>(all) == 1);
    for (const auto& one : all)
        if (const auto* message = std::get_if<news::Message>(&one))
            CHECK(message->link.empty());

    CHECK_FALSE(host.room.byServer());
    host.wire.server(R"({"t":"relay","mode":"server"})");
    host.wire.server(R"({"t":"relay","mode":"nonsense"})");
    CHECK(count<news::ByServer>(host.after(1)) == 1);
    CHECK(host.room.byServer());
    host.wire.server(R"({"t":"relay","mode":"direct"})");
    host.after(1);
    CHECK_FALSE(host.room.byServer());
    host.wire.server(R"({"t":"welcome","iceServers":[],"relay":"server"})");
    host.after(1);
    CHECK(host.room.byServer());

    host.wire.said.clear();
    host.after(29'000);
    CHECK(host.wire.said.empty());
    host.after(1000);
    CHECK(host.wire.said == std::vector<std::string>{"ping"});
    host.after(30'000);
    CHECK(host.wire.said.size() == 2);
}

TEST_CASE("by hand: an offer waits for the ways to it, but not for long") {
    Player host("");
    const auto tokenIn = [](const std::vector<net::ConnectionNews>& all) {
        std::optional<std::string> out;
        for (const auto& one : all)
            if (const auto* token = std::get_if<news::Token>(&one))
                out = net::fromBase64(token->text);
        return out;
    };
    host.after(1);
    host.room.offerByHand();
    REQUIRE(host.wire.offers.size() == 1);
    const std::string link = host.wire.offers[0];
    CHECK(host.words() == Words::MakingOffer);
    CHECK_FALSE(tokenIn(host.after(1700)));
    host.wire.descriptions[link] = {"offer", "all of it"};
    CHECK(tokenIn(host.after(100)) == R"({"type":"offer","sdp":"all of it"})");
    CHECK(host.words() == Words::OfferReady);
    CHECK_FALSE(tokenIn(host.after(5000)));
    // Another in its place, as soon as all is found
    host.room.offerByHand();
    CHECK(host.wire.dropped.back() == link);
    const std::string second = host.wire.offers[1];
    CHECK(second != link);
    host.wire.descriptions[second] = {"offer", "two"};
    host.wire.say(net::wire::Gathered{second});
    CHECK(tokenIn(host.after(1)) == R"({"type":"offer","sdp":"two"})");
    host.room.takeAnswerByHand(net::base64(R"({"type":"answer","sdp":"theirs"})"));
    CHECK(host.wire.taken == std::vector<std::pair<std::string, std::string>>{{second, "theirs"}});
    CHECK(host.words() == Words::AnswerTaken);
    // It has been answered: nothing more to take
    host.room.takeAnswerByHand(net::base64(R"({"type":"answer","sdp":"again"})"));
    CHECK(host.wire.taken.size() == 1);
    host.wire.link(second);
    host.after(1);
    CHECK(host.words() == Words::Connected);
    host.wire.state(second, Link::Closed);
    host.after(1);
    CHECK(host.words() == Words::PeerLeft);

    Player guest("");
    for (const char* bad : {"", "%%%", "bm8="}) {
        guest.room.answerByHand(bad);
        CHECK(guest.words() == Words::BadToken);
    }
    guest.room.answerByHand(net::base64(R"({"type":"answer","sdp":"x"})"));
    CHECK(guest.words() == Words::BadToken);
    CHECK(guest.wire.answers.empty());
    guest.room.answerByHand(net::base64(R"({"type":"offer","sdp":"x"})"));
    CHECK(guest.wire.answers.size() == 1);
}

TEST_CASE("an ended room leaves nothing behind") {
    Player guest;
    joined(guest);
    guest.room.fail(Words::OtherVersion);
    CHECK(guest.words() == Words::OtherVersion);
    CHECK(guest.state() == State::Failed);
    CHECK(guest.wire.links.empty());
    CHECK_FALSE(guest.wire.open);
    // What was still under way
    guest.wire.server(R"({"t":"welcome","id":"x","iceServers":[]})");
    guest.wire.say(net::wire::PeerText{"room_host", "late"});
    guest.wire.link("room_host");
    const auto all = guest.after(1);
    CHECK(count<news::Message>(all) == 0);
    CHECK(count<news::Welcomed>(all) == 0);
    CHECK(count<news::Linked>(all) == 0);
    CHECK(guest.state() == State::Failed);
    // Every word there is
    for (int i = 0; i <= static_cast<int>(Words::BadToken); i++) {
        ConnectionStatus status;
        status.words = static_cast<Words>(i);
        CHECK(net::wordsOf(status).size() > 8);
    }
    const auto tokens = net::RoomConnection::newTokens();
    CHECK(tokens.host.size() == 36);
    CHECK(tokens.host != tokens.guest);
}

TEST_CASE("a guest takes the host's answer and ways, and what comes over the link") {
    Player guest;
    joined(guest);
    CHECK(guest.wire.taken == std::vector<std::pair<std::string, std::string>>{{"room_host", "theirs"}});
    // Answered: it no longer gives up
    CHECK(guest.after(20'000).empty());
    guest.wire.server(R"({"t":"signal","data":{"candidate":{"candidate":"way"}}})");
    guest.wire.server(R"({"t":"signal","data":{"candidate":{"candidate":""}}})");
    guest.wire.server(R"({"t":"signal"})");
    guest.wire.server(R"({"t":"room_state","state":{}})");
    guest.wire.say(net::wire::PeerText{"room_host", "words"});
    guest.wire.say(net::wire::PeerText{"nobody", "words"});
    guest.wire.say(net::wire::PeerText{"room_host", std::string(net::kLongestMessage * 3 + 1, 'x')});
    guest.wire.say(net::wire::PeerBytes{"room_host", {1, 2}});
    guest.wire.say(net::wire::PeerBytes{"nobody", {1, 2}});
    guest.wire.say(net::wire::PeerBytes{"room_host", std::vector<std::uint8_t>(12 * 1024 + 1)});
    const auto all = guest.after(1);
    CHECK(guest.wire.candidates == std::vector<std::pair<std::string, std::string>>{{"room_host", "way|0"}});
    CHECK(count<news::ServerSaid>(all) == 1);
    REQUIRE(count<news::Message>(all) == 1);
    REQUIRE(count<news::States>(all) == 1);
    for (const auto& one : all) {
        if (const auto* message = std::get_if<news::Message>(&one)) {
            CHECK(message->link == "room_host");
            CHECK(message->text == "words");
        }
        if (const auto* states = std::get_if<news::States>(&one)) {
            CHECK(states->link == "room_host");
            CHECK(states->bytes == std::vector<std::uint8_t>{1, 2});
        }
    }
    guest.wire.server(R"({"t":"kicked","reason":"host_kicked"})");
    const auto out = guest.after(1);
    CHECK(count<news::Kicked>(out) == 1);
    CHECK(count<news::Unlinked>(out) == 1);
    CHECK(count<news::StatusChanged>(out) == 1);
    CHECK(guest.room.status().links == 0);

    // The code is kept for whoever has to enter a password
    Player asked;
    asked.room.join("ABC", "");
    asked.wire.server(R"({"t":"password","wrong":false})");
    asked.after(1);
    CHECK(asked.room.status().code == "ABC");
}

TEST_CASE("a guest's pauses begin anew once it is back, and a link still being made outlives the server") {
    Player guest;
    joined(guest);
    std::size_t tries = 1;
    for (int round = 0; round < 2; round++) {
        for (const double pause : {1000.0, 3000.0}) {
            guest.wire.say(net::wire::SocketClosed{});
            guest.after(1);
            CHECK_FALSE(guest.wire.open);
            guest.after(pause - 1);
            CHECK(guest.wire.opened.size() == tries);
            guest.after(1);
            CHECK(guest.wire.opened.size() == ++tries);
            CHECK(guest.after(20'000).empty());
        }
        guest.wire.server(R"({"t":"welcome","id":"x","iceServers":[]})");
        guest.after(1);
    }

    Player slow;
    slow.room.join("ABC", "");
    slow.wire.server(R"({"t":"welcome","id":"x","iceServers":[]})");
    slow.wire.server(R"({"t":"signal","data":{"sdp":{"type":"answer","sdp":"theirs"}}})");
    slow.after(1);
    slow.wire.say(net::wire::SocketClosed{});
    slow.after(1);
    CHECK(slow.state() == State::Connecting);
    slow.after(20'000);
    CHECK(slow.wire.opened.size() == 1);
    slow.wire.link("room_host");
    slow.after(1);
    CHECK(slow.words() == Words::Connected);
}

TEST_CASE(
    "by hand: a link that dies before its offer is ready makes none, and one of several leaves the rest") {
    Player host("");
    host.room.offerByHand();
    const std::string first = host.wire.offers.back();
    host.wire.state(first, Link::Failed);
    host.after(1);
    CHECK(host.words() == Words::PeerBlocked);
    host.wire.descriptions[first] = {"offer", "late"};
    CHECK(count<news::Token>(host.after(3000)) == 0);

    std::vector<std::string> links;
    for (int i = 0; i < 2; i++) {
        host.room.offerByHand();
        links.push_back(host.wire.offers.back());
        // Not begun when the time is up: a little later, and then once
        CHECK(count<news::Token>(host.after(2000)) == 0);
        host.wire.descriptions[links.back()] = {"offer", "x"};
        CHECK(count<news::Token>(host.after(49)) == 0);
        CHECK(count<news::Token>(host.after(1)) == 1);
        host.wire.say(net::wire::Gathered{links.back()});
        CHECK(count<news::Token>(host.after(1)) == 0);
        host.room.takeAnswerByHand(net::base64(R"({"type":"answer","sdp":"a"})"));
        host.wire.link(links.back());
        host.after(1);
    }
    CHECK(host.room.status().links == 2);
    host.wire.say(net::wire::StatesClosed{links[0]});
    CHECK(count<news::StatusChanged>(host.after(1)) == 1);
    CHECK(host.room.status().links == 1);
    CHECK(host.words() == Words::Connected);
    // Nothing by hand is told a server
    host.wire.open = true;
    host.wire.say(net::wire::Found{links[1], {"way", "0"}});
    host.after(1);
    CHECK(host.wire.said.empty());
    host.room.leave();
    CHECK(host.room.status().links == 0);
    CHECK(count<news::Unlinked>(host.after(1)) == 1);
}
