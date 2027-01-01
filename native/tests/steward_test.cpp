#include "net/steward/road_yellow.hpp"
#include "net/steward/steward.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

// Made-up incidents that the web version's own race control judged (tools/steward-reference.ts): ours has to
// make the same calls at the same moments

namespace {

namespace net = lcd::net;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        const char* other = std::getenv("LCD_STEWARD_REFERENCE");
        const std::string file =
            other != nullptr ? other : LCD_REPOSITORY "/native/tests/steward_reference.json";
        std::ifstream in(file, std::ios::binary);
        REQUIRE_MESSAGE(in, file);
        return Json::parse(in);
    }();
    return all;
}

std::string peerOf(const Json& number) {
    return "p" + std::to_string(number.get<int>());
}

/// As the web sends it
Json written(const net::Call& call) {
    Json out{{"n", call.number},
             {"kind", net::kCallWords[static_cast<std::size_t>(call.kind)]},
             {"reason", net::kReasonWords[static_cast<std::size_t>(call.reason)]},
             {"peer", call.peer},
             {"atS", call.at}};
    if (call.other)
        out["other"] = *call.other;
    if (call.seconds)
        out["seconds"] = *call.seconds;
    if (call.ghostFor)
        out["ghostS"] = *call.ghostFor;
    if (call.ghostUntil)
        out["ghostUntilS"] = *call.ghostUntil;
    if (call.next)
        out["next"] = net::kCallWords[static_cast<std::size_t>(*call.next)];
    if (call.nextIn)
        out["inS"] = *call.nextIn;
    return out;
}

net::CarPacket packetOf(const Json& row) {
    net::CarPacket out;
    std::size_t i = 0;
    const auto next = [&row, &i]() -> double { return row.at(i++); };
    out.peer = peerOf(row.at(i++));
    out.at = next();
    i++; // when it came
    out.position[0] = next();
    out.position[2] = next();
    out.turn = {0.0, next(), 0.0, next()};
    out.velocity[0] = next();
    out.velocity[2] = next();
    out.spin[1] = next();
    out.speedKmh = next();
    out.brake = next();
    out.throttle = next();
    out.along = next();
    const double distance = next();
    const unsigned flags = row.at(i);
    out.inPits = (flags & 1U) != 0;
    out.offTrack = (flags & 2U) != 0;
    out.hazard = (flags & 4U) != 0;
    if ((flags & 8U) == 0) {
        net::RaceProgress& said = out.info.race.emplace();
        said.race = "race7";
        said.distance = distance;
    }
    return out;
}

std::string judge(const Json& game) {
    std::vector<std::string> grid;
    for (int i = 0; i < game.at("count").get<int>(); i++)
        grid.push_back("p" + std::to_string(i));
    net::Steward steward("race7", grid,
                         {.lap = game.at("lap"),
                          .openingTruce = game.at("truce"),
                          .noTouches = game.at("noTouches"),
                          .startsAt = game.at("startsAt")});
    std::vector<std::string> exempt;
    for (const Json& one : game.at("exempt"))
        exempt.push_back(peerOf(one));
    steward.setExempt(exempt);
    std::size_t n = 0;
    for (const Json& step : game.at("steps")) {
        for (const Json& it : step.at(0))
            steward.report(peerOf(it.at(0)), peerOf(it.at(1)), it.at(2), it.at(3), it.at(4));
        for (const Json& it : step.at(1)) {
            const std::string what = it.at(0);
            if (what == "left")
                steward.left(peerOf(it.at(1)), it.at(2));
            else if (what == "back")
                steward.back(peerOf(it.at(1)));
            else
                steward.finished(peerOf(it.at(1)));
        }
        for (const Json& row : step.at(2)) {
            const net::CarPacket packet = packetOf(row);
            steward.hear(packet.peer, packet, row.at(2));
        }
        Json ours = Json::array();
        for (const net::Call& call : steward.tick(step.at(3)))
            ours.push_back(written(call));
        if (ours != step.at(4))
            return "step " + std::to_string(n) + "\n theirs " + step.at(4).dump() + "\n ours   " +
                   ours.dump();
        n++;
    }
    for (std::size_t i = 0; i < grid.size(); i++) {
        const Json& end = game.at("end").at(i);
        CHECK(steward.penalty(grid[i]) == end.at(0).get<double>());
        CHECK(steward.isDisqualified(grid[i]) == (end.at(1) == 1));
        CHECK(steward.isRemoved(grid[i]) == (end.at(2) == 1));
    }
    return {};
}

} // namespace

TEST_CASE("steward: made-up incidents are judged as on the web") {
    const Json& games = reference().at("games");
    REQUIRE_FALSE(games.empty());
    int wrong = 0;
    for (const Json& game : games) {
        const std::string found = judge(game);
        CHECK_MESSAGE(found.empty(), "game ", game.at("game").get<int>(), ": ", found);
        if (!found.empty() && ++wrong > 4)
            break;
    }
}

TEST_CASE("steward: the yellow flag for who is in trouble ahead is the web's") {
    const Json& games = reference().at("yellows");
    REQUIRE_FALSE(games.empty());
    for (std::size_t g = 0; g < games.size(); g++) {
        const Json& game = games[g];
        net::RoadYellow yellow;
        std::size_t n = 0;
        for (const Json& step : game.at("steps")) {
            std::vector<net::RoadYellow::Car> cars;
            for (const Json& row : step.at(4)) {
                net::RoadYellow::Car& car = cars.emplace_back();
                car = {.peer = peerOf(row.at(0)),
                       .s = row.at(1),
                       .lateral = row.at(2),
                       .halfWidth = 5.0,
                       .speed = row.at(3),
                       .along = row.at(4),
                       .hazard = row.at(5) == 1,
                       .racing = row.at(6) == 1,
                       .distance = row.at(7)};
                if (!row.at(8).is_null())
                    car.own = row.at(8).get<double>();
            }
            const double now = step.at(1);
            yellow.update(step.at(0),
                          {.now = now,
                           .s = step.at(2),
                           .lap = game.at("lap"),
                           .racing = step.at(3) == 1,
                           .first = game.at("first")},
                          cars);
            std::vector<lcd::RaceCall> told = yellow.told(now);
            // No more are shown at a time
            told.resize(std::min<std::size_t>(told.size(), 2));
            const Json& feed = step.at(7);
            bool same = yellow.shown() == (step.at(5) == 1) && told.size() == feed.size();
            for (std::size_t i = 0; same && i < told.size(); i++)
                same = told[i].id % 1000 == feed[i].at(0).get<std::uint64_t>() &&
                       (told[i].kind == lcd::RaceCall::Kind::Green) == (feed[i].at(1) == 1);
            // As the flag comes out its call says why
            if (const int why = step.at(6); same && why != 0 && told.size() > 0 && told[0].at == now &&
                                            told[0].kind != lcd::RaceCall::Kind::Green)
                same = static_cast<int>(told[0].ahead) == why;
            REQUIRE_MESSAGE(same, "game ", g, ", step ", n);
            n++;
        }
    }
}
