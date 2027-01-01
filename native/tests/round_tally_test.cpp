#include "career/round_tally.hpp"
#include "career_reference.hpp"
#include "sim/lap_recording.hpp"

#include <doctest/doctest.h>

#include <algorithm>

using namespace lcd::career;
using Json = nlohmann::json;

namespace {

std::optional<double> time(const Json& from, const char* name) {
    return from.contains(name) && from[name].is_number() ? std::optional(from[name].get<double>())
                                                         : std::nullopt;
}

RaceView viewOf(const Json& from) {
    RaceView out;
    out.phase = from["phase"] == "lights"   ? RaceView::Phase::Lights
                : from["phase"] == "racing" ? RaceView::Phase::Racing
                                            : RaceView::Phase::Finished;
    out.lap = from["lap"];
    out.place = from["position"];
    if (from.contains("totalLaps"))
        out.laps = from["totalLaps"].get<int>();
    out.virtualSafetyCar = from.contains("vsc");
    for (const Json& car : from["standings"])
        out.cars.push_back({car["driverCode"], car["isPlayer"], car["lap"], time(car, "lastLapMs"),
                            car.value("retired", false), car["finished"], car["inPit"]});
    if (from.contains("results"))
        for (const Json& car : from["results"])
            out.results.push_back({car["driverCode"], car["isPlayer"],
                                   car.contains("lapsCompleted")
                                       ? std::optional(car["lapsCompleted"].get<int>())
                                       : std::nullopt,
                                   car["dnf"]});
    if (from.contains("qualifying"))
        for (const Json& car : from["qualifying"])
            out.qualifying.push_back({car["isPlayer"], time(car, "lapMs")});
    if (from.contains("playerCalls"))
        for (const Json& call : from["playerCalls"])
            out.calls.push_back({call["lap"], call["reason"]});
    return out;
}

Json number(const std::optional<double>& x) {
    return x ? Json(*x) : Json();
}

} // namespace

TEST_CASE("what a round's race tells of the player, as the web counts it") {
    for (const Json& race : careerReference()["tallies"]) {
        RoundTally tally;
        RaceView view;
        std::size_t seen = 0;
        for (const Json& read : race["reads"]) {
            for (; seen < read["after"].get<std::size_t>(); seen++) {
                const Json& now = race["seen"][seen];
                if (now.contains("again")) {
                    tally.restart();
                    continue;
                }
                view = viewOf(now["race"]);
                const auto realism = std::ranges::find(lcd::kRealismOrder, now["realism"].get<std::string>());
                tally.see(view, static_cast<int>(realism - lcd::kRealismOrder.begin()), race["laps"]);
            }
            CAPTURE(seen);
            const lcd::LapMarks marks{read["marks"]["strikes"], read["marks"]["offs"],
                                      read["marks"].value("autopilot", std::vector<int>{})};
            const RoundTally::Live live = tally.live(view.calls, marks);
            CHECK(Json{{"lapsDone", live.lapsDone},
                       {"cleanLaps", live.cleanLaps},
                       {"incidents", live.incidents},
                       {"lapsLed", live.lapsLed}} == read["live"]);
            const RoundTally::Result r = tally.result(view, marks, read.value("base", 1.0));
            Json pace{{"playerMedianMs", number(r.pace.player)},
                      {"fieldMedianMs", number(r.pace.field)},
                      {"playerQualifyingMs", number(r.pace.playerQualifying)},
                      {"fieldQualifyingMedianMs", number(r.pace.fieldQualifying)}};
            if (read.contains("base"))
                pace["qualifyingRefBase"] = r.pace.qualifyingBase;
            const Json got{{"lapsLed", r.lapsLed},
                           {"avgPos", number(r.meanPlace)},
                           {"cleanLaps", r.cleanLaps},
                           {"incidents", r.incidents},
                           {"realism", r.realism
                                           ? Json(lcd::kRealismOrder.at(static_cast<std::size_t>(*r.realism)))
                                           : Json()},
                           {"lapsCompleted", r.lapsDone},
                           {"pace", pace}};
            CHECK(sorted(got) == sorted(read["result"]));
        }
    }
}
