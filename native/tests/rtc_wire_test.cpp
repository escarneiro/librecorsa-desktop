#include "net/room_connection.hpp"
#include "online/rtc_wire.hpp"
#include "room_server.hpp"

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

// Two of us on this computer, in a room by the network: the links are real, only the server is a small one of
// the tests'. LCD_ROOM_SERVER=ws://127.0.0.1:8787/api: the web's own server run here, for a trial
// (native/README.md)

namespace {

using namespace std::chrono_literals;
using lcd::net::ConnectionStatus;
using lcd::net::RoomConnection;
namespace news = lcd::net::news;

double nowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

/// Somebody with the program open
struct Player {
    explicit Player(const std::string& server, RoomConnection::Tokens secrets = RoomConnection::newTokens(),
                    std::string certificates = {})
        : wire(std::move(certificates)),
          room(wire, std::move(secrets), server, [this] { return chance(random); }) {}

    void step() {
        for (lcd::net::ConnectionNews& one : room.step(nowMs())) {
            if (const auto* linked = std::get_if<news::Linked>(&one))
                links.push_back(linked->link);
            else if (const auto* gone = std::get_if<news::Unlinked>(&one))
                std::erase(links, gone->link);
            else if (const auto* message = std::get_if<news::Message>(&one))
                messages.push_back(message->text);
            else if (auto* car = std::get_if<news::States>(&one))
                states.push_back(std::move(car->bytes));
            else if (auto* welcomed = std::get_if<news::Welcomed>(&one)) {
                welcomes++;
                settings = welcomed->settings;
                room.introduce(name, std::nullopt);
            } else if (auto* token = std::get_if<news::Token>(&one))
                tokens.push_back(std::move(token->text));
        }
    }

    std::mt19937 random{std::random_device()()};
    std::uniform_real_distribution<double> chance;
    std::string name = "peer_a";
    lcd::online::RtcWire wire;
    RoomConnection room;
    std::vector<std::string> links;
    std::vector<std::string> messages;
    std::vector<std::vector<std::uint8_t>> states;
    std::vector<std::string> tokens;
    std::optional<lcd::net::RoomSettings> settings;
    int welcomes = 0;
};

bool until(const std::vector<Player*>& players, const std::function<bool()>& so,
           std::chrono::seconds most = 15s) {
    const auto end = std::chrono::steady_clock::now() + most;
    while (std::chrono::steady_clock::now() < end) {
        for (Player* player : players)
            player->step();
        if (so())
            return true;
        std::this_thread::sleep_for(2ms);
    }
    // What became of them, for whoever reads the failure
    for (const Player* player : players)
        MESSAGE(player->name << ": " << lcd::net::wordsOf(player->room.status()) << " ("
                             << player->room.status().links << " links)");
    return false;
}

/// The tests' server, or the one named for a trial
struct Server {
    Server() {
        if (std::getenv("LCD_ROOM_SERVER") == nullptr)
            own.emplace();
    }
    std::string address() const { return own ? own->address() : std::getenv("LCD_ROOM_SERVER"); }
    std::optional<lcd::test::RoomServer> own;
};

using Words = ConnectionStatus::Words;

} // namespace

TEST_CASE("two players find each other by a room's code, and hear each other") {
    Server server;
    Player host(server.address());
    Player guest(server.address());
    guest.name = "peer_b";
    const std::string code = host.room.host("", "");
    CHECK(code.size() == 6);
    REQUIRE(until({&host}, [&] { return host.welcomes == 1; }));
    CHECK(host.room.status().words == Words::Open);
    guest.room.join("LC-" + code, "");
    REQUIRE(until({&host, &guest}, [&] {
        return !host.links.empty() && !guest.links.empty() && host.room.status().links == 1 &&
               guest.room.status().links == 1;
    }));
    REQUIRE(guest.settings);
    CHECK(host.room.status().words == Words::Connected);
    CHECK(guest.room.status().words == Words::Connected);

    host.wire.sendMessage(host.links[0], "hello, é");
    guest.wire.sendMessage(guest.links[0], std::string(60'000, 'x'));
    const std::vector<std::uint8_t> car{1, 2, 0, 255};
    // (States may get lost: one of several arrives)
    REQUIRE(until({&host, &guest}, [&] {
        host.wire.sendState(host.links[0], car);
        guest.wire.sendState(guest.links[0], car);
        return !host.messages.empty() && !guest.messages.empty() && !host.states.empty() &&
               !guest.states.empty();
    }));
    CHECK(guest.messages[0] == "hello, é");
    CHECK(host.messages[0] == std::string(60'000, 'x'));
    CHECK(host.states[0] == car);
    CHECK(guest.states[0] == car);
    CHECK_FALSE(host.wire.isRelayed(host.links[0]));

    // One more
    Player third(server.address());
    third.name = "peer_c";
    third.room.join(code, "");
    REQUIRE(until({&host, &guest, &third},
                  [&] { return host.room.status().links == 2 && third.room.status().links == 1; }));

    guest.room.leave();
    CHECK(guest.room.status().state == ConnectionStatus::State::Idle);
    REQUIRE(until({&host, &guest, &third}, [&] { return host.room.status().links == 1; }));
    // The host is gone, and the one left hears of it
    host.room.leave();
    REQUIRE(until({&third}, [&] { return third.room.status().state == ConnectionStatus::State::Failed; }));
    CHECK(third.room.status().words == Words::LostHost);
}

TEST_CASE("a room that isn't there, and one with a password") {
    Server server;
    Player host(server.address());
    Player guest(server.address());
    guest.name = "peer_b";
    const auto join = [&](const std::string& code, const std::string& password) {
        guest.room.join(code, password);
        REQUIRE(until({&host, &guest},
                      [&] { return guest.room.status().state != ConnectionStatus::State::Connecting; }));
        return guest.room.status().words;
    };
    CHECK(join("ZZZZ22", "") == Words::NotFound);
    host.room.host("LEAG7", "Sécret");
    REQUIRE(until({&host}, [&] { return host.welcomes == 1; }));
    CHECK(join("LEAG7", "") == Words::PasswordNeeded);
    CHECK(guest.room.status().code == "LEAG7");
    CHECK(join("LEAG7", "sécret") == Words::PasswordWrong);
    CHECK(join("leag7", "Sécret") == Words::Connected);

    // The code is taken, but for the same computer come back
    Player other(server.address());
    other.room.host("LEAG7", "");
    REQUIRE(
        until({&host, &other}, [&] { return other.room.status().state == ConnectionStatus::State::Failed; }));
    CHECK(other.room.status().words == Words::OpenElsewhere);

    Player nowhere("ws://127.0.0.1:9");
    nowhere.room.host("", "");
    REQUIRE(
        until({&nowhere}, [&] { return nowhere.room.status().state == ConnectionStatus::State::Failed; }));
    CHECK(nowhere.room.status().words == Words::Unreachable);
}

TEST_CASE("a lost server is found again, and the players stay linked meanwhile") {
    if (std::getenv("LCD_ROOM_SERVER") != nullptr)
        return;
    Server server;
    Player host(server.address());
    Player guest(server.address());
    guest.name = "peer_b";
    const std::string code = host.room.host("", "");
    REQUIRE(until({&host}, [&] { return host.welcomes == 1; }));
    guest.room.join(code, "");
    REQUIRE(until({&host, &guest},
                  [&] { return host.room.status().links == 1 && guest.room.status().links == 1; }));
    server.own->cut();
    REQUIRE(until({&host, &guest}, [&] { return !host.room.serverIsOpen() && !guest.room.serverIsOpen(); }));
    CHECK(host.room.status().words == Words::Connected);
    REQUIRE(until({&host, &guest}, [&] { return host.welcomes == 2 && guest.welcomes == 2; }));
    CHECK(host.room.status().links == 1);
    CHECK(guest.room.status().links == 1);
    // Another still finds the room
    Player third(server.address());
    third.name = "peer_c";
    third.room.join(code, "");
    CHECK(until({&host, &guest, &third}, [&] { return host.room.status().links == 2; }));
}

TEST_CASE("two players connect by hand, without any server") {
    Player host("");
    Player guest("");
    guest.name = "peer_b";
    host.room.offerByHand();
    REQUIRE(until({&host}, [&] { return host.tokens.size() == 1; }));
    CHECK(host.room.status().words == Words::OfferReady);
    guest.room.answerByHand("rubbish");
    CHECK(guest.room.status().words == Words::BadToken);
    guest.room.answerByHand(" " + host.tokens[0] + "\n");
    REQUIRE(until({&host, &guest}, [&] { return guest.tokens.size() == 1; }));
    CHECK(guest.room.status().words == Words::AnswerReady);
    // The wrong one of the two: the offer still stands
    host.room.takeAnswerByHand(host.tokens[0]);
    CHECK(host.room.status().words == Words::BadToken);
    host.room.takeAnswerByHand(guest.tokens[0]);
    REQUIRE(until({&host, &guest}, [&] {
        return !host.links.empty() && !guest.links.empty() && host.room.status().links == 1 &&
               guest.room.status().links == 1;
    }));
    guest.wire.sendMessage(guest.links[0], "there");
    REQUIRE(until({&host, &guest}, [&] { return !host.messages.empty(); }));

    // One more offer leaves the first player where they are
    Player third("");
    host.room.offerByHand();
    REQUIRE(until({&host}, [&] { return host.tokens.size() == 2; }));
    third.room.answerByHand(host.tokens[1]);
    REQUIRE(until({&host, &guest, &third}, [&] { return third.tokens.size() == 1; }));
    host.room.takeAnswerByHand(third.tokens[0]);
    CHECK(until({&host, &guest, &third}, [&] { return host.room.status().links == 2; }));
    CHECK(guest.room.status().links == 1);
}

TEST_CASE("a server is spoken to in secret, if somebody trusted vouches for it") {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / ("lcd-papers-" + std::to_string(std::random_device()()));
    std::filesystem::create_directories(folder);
    const auto papers = [&folder](const std::string& name) {
        const std::string base = (folder / name).string();
        const std::string make =
            "openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes "
            "-days 2 -subj /CN=localhost -addext subjectAltName=DNS:localhost -keyout \"" +
            base + ".key\" -out \"" + base + ".pem\" 2>&1";
        std::string said;
        if (FILE* const run = popen(make.c_str(), "r")) {
            std::array<char, 256> line{};
            while (std::fgets(line.data(), static_cast<int>(line.size()), run) != nullptr)
                said += line.data();
            if (pclose(run) == 0)
                return true;
        }
        MESSAGE("no certificate could be made: " << said);
        return false;
    };
    const auto read = [&folder](const char* name) {
        std::ifstream in(folder / name);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    if (papers("ours") && papers("theirs")) {
        lcd::test::RoomServer server(
            0, lcd::test::RoomServer::Papers{.certificate = read("ours.pem"), .key = read("ours.key")});
        const std::string address = "wss://localhost:" + std::to_string(server.port());
        // Among others, as on any computer
        Player trusts(address, RoomConnection::newTokens(), read("theirs.pem") + read("ours.pem"));
        trusts.room.host("SECRET", "");
        CHECK(until({&trusts}, [&] { return trusts.room.status().words == Words::Open; }));
        Player doubts(address, RoomConnection::newTokens(), read("theirs.pem"));
        doubts.room.host("DOUBTS", "");
        CHECK(
            until({&doubts}, [&] { return doubts.room.status().state == ConnectionStatus::State::Failed; }));
        CHECK(doubts.room.status().words == Words::Unreachable);
    }
    std::filesystem::remove_all(folder);
}
