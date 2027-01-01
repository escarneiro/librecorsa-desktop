#include "net/messages.hpp"
#include "net/race_grid.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

// A room's messages next to the web version's own (tools/room-messages-reference.ts)

namespace {

using Json = nlohmann::json;
namespace net = lcd::net;

const Json& reference() {
    static const Json all = [] {
        // (LCD_ROOM_MESSAGES_REFERENCE: another file's, such as one made with WIDE=1)
        const char* other = std::getenv("LCD_ROOM_MESSAGES_REFERENCE");
        const std::string file =
            other != nullptr ? other : LCD_REPOSITORY "/native/tests/room_messages_reference.json";
        std::ifstream in(file, std::ios::binary);
        REQUIRE_MESSAGE(in, file);
        return Json::parse(in);
    }();
    return all;
}

std::optional<std::string> maybe(const Json& v) {
    return v.is_null() ? std::nullopt : std::optional(v.get<std::string>());
}

} // namespace

TEST_CASE("a room's message is taken, put right or refused as the web version does") {
    std::map<std::string, std::pair<int, int>> kinds;
    for (const Json& one : reference().at("messages")) {
        const std::string text = one[0];
        CAPTURE(text);
        const std::optional<net::Message> message = net::readMessage(text);
        const std::optional<std::string> ours =
            message ? std::optional(net::writeMessage(*message)) : std::nullopt;
        CHECK_MESSAGE(ours == maybe(one[1]),
                      "ours: " << ours.value_or("refused") << "\nthe web: " << one[1].dump());
        if (!message)
            continue;
        // What was put right stays as it is
        const std::optional<net::Message> again = net::readMessage(*ours);
        REQUIRE(again);
        CHECK(net::writeMessage(*again) == *ours);
        kinds[ours->substr(0, ours->find(',') == std::string::npos ? 20 : ours->find(','))].first++;
    }
    CHECK(kinds.size() >= 19);
}

TEST_CASE("a message says who sent it, and may be for one alone") {
    const auto got =
        net::readEnvelope(R"({"ctl":{"type":"ready","ready":true},"from":"peer_a","to":"host"})");
    REQUIRE(got);
    CHECK(got->from == "peer_a");
    CHECK(got->to == "host");
    CHECK(std::get<net::Ready>(got->message).ready);
    CHECK(net::writeEnvelope(*got) == R"({"ctl":{"type":"ready","ready":true},"from":"peer_a","to":"host"})");
    CHECK(net::writeEnvelope({net::Ping{2.5}, "a", {}}) == R"({"ctl":{"type":"ping","t0":2.5},"from":"a"})");
    CHECK_FALSE(net::readEnvelope(R"({"ctl":{"type":"ready"}})"));
    CHECK_FALSE(net::readEnvelope(R"({"from":"a"})"));
    CHECK_FALSE(net::readEnvelope(R"({"ctl":{"type":"nothing"},"from":"a"})"));
    CHECK_FALSE(net::readEnvelope("null"));
    // Too long, whatever is in it
    const std::string fits =
        R"({"ctl":{"type":"ready"},"from":")" + std::string(net::kLongestMessage - 34, 'a') + "\"}";
    CHECK(fits.size() == net::kLongestMessage);
    CHECK(net::readEnvelope(fits));
    CHECK_FALSE(net::readEnvelope(fits + " "));
}

TEST_CASE("a room's settings are held to what its kind of room may have") {
    for (const Json& one : reference().at("lobbySettings")) {
        CAPTURE(one.dump());
        const std::optional<std::string> kind = maybe(one[1]);
        const net::RoomSettings settings = net::readSettings(
            one[0].get<std::string>(), !kind               ? std::nullopt
                                       : *kind == "public" ? std::optional(net::RoomKind::Public)
                                                           : std::optional(net::RoomKind::Private));
        CHECK(net::writeSettings(settings) == one[2].get<std::string>());
    }
}

TEST_CASE("the grid is the web version's") {
    for (const Json& one : reference().at("grids")) {
        CAPTURE(one.dump());
        const auto peers = one.at("peers").get<std::vector<std::string>>();
        std::optional<net::BestLaps> laps;
        if (!one.at("laps").is_null()) {
            laps.emplace();
            for (const Json& lap : one.at("laps"))
                laps->insert_or_assign(lap[0].get<std::string>(),
                                       lap[1].is_null() ? std::nullopt : std::optional(lap[1].get<double>()));
        }
        const std::string order = one.at("order");
        const net::GridOrder by = order == "random"    ? net::GridOrder::Random
                                  : order == "reverse" ? net::GridOrder::Reverse
                                                       : net::GridOrder::Qualifying;
        std::size_t at = 0;
        const auto grid = net::raceGrid(peers, by, laps, one.at("after"),
                                        [&] { return one.at("chances")[at++].get<double>(); });
        CHECK(Json(grid) == one.at("grid"));
        std::vector<std::string> unique;
        for (const std::string& peer : peers)
            if (std::find(unique.begin(), unique.end(), peer) == unique.end())
                unique.push_back(peer);
        Json times = Json::array();
        for (const net::QualifyingTime& time : net::classified(unique, laps.value_or(net::BestLaps())))
            times.push_back({{"peer", time.peer}, {"ms", time.lap ? Json(*time.lap) : Json()}});
        CHECK(times == one.at("times"));
    }
}

TEST_CASE("which cars a room lets in, and how their class starts") {
    CHECK(reference().at("rulesSeen").size() == 30);
    for (const Json& one : reference().at("rulesSeen")) {
        CAPTURE(one.dump());
        CHECK(net::classOfVehicle(one[0].get<std::string>()) == one[1].get<std::string>());
        CHECK((net::startOfClass(one[1].get<std::string>()) == net::StartKind::Rolling) ==
              (one[2] == "rolling"));
    }
    CHECK(net::classOfVehicle("tractor").empty());
    for (const Json& one : reference().at("allowed")) {
        CAPTURE(one.dump());
        const net::CarRule rule{one[0], maybe(one[1])};
        CHECK(rule.restricts() == one[3].get<bool>());
        CHECK(rule.allows(maybe(one[2])) == one[4].get<bool>());
        CHECK(rule.allows(maybe(one[2]), true) == one[5].get<bool>());
    }
}

TEST_CASE("numbers, teams and a race director's words as they may be shown") {
    for (const Json& one : reference().at("typed")) {
        CAPTURE(one.dump());
        CHECK(net::carNumber(one[0].get<std::string>()) == maybe(one[1]));
    }
    for (const Json& one : reference().at("teams")) {
        CAPTURE(one.dump());
        CHECK(net::teamName(one[0].get<std::string>()) == maybe(Json::parse(one[1].get<std::string>())));
    }
    for (const Json& one : reference().at("words")) {
        CAPTURE(one.dump());
        CHECK(net::directorWords(one[0].get<std::string>()) ==
              Json::parse(one[1].get<std::string>()).get<std::string>());
    }
}
