#include "career/live_round.hpp"

#include "core/jsmath.hpp"

#include <algorithm>

namespace lcd::career {

std::optional<LivePanel> livePanel(const Career& career, const RacePlan& plan, const LiveRound& live) {
    const Series* series = career.season ? seriesOf(career.season->series) : nullptr;
    if (series == nullptr || plan.round >= std::ssize(career.season->rounds) ||
        career.season->rounds[static_cast<std::size_t>(plan.round)])
        return std::nullopt;
    RoundResult round;
    round.laps = round.lapsDone = live.laps;
    round.place = live.place;
    round.grid = live.grid.value_or(career.season->race.grid);
    round.lapsLed = live.lapsLed;
    round.fastestLap = live.fastestLap;
    round.penalty = live.penalty;
    int place = 0;
    for (const LiveRound::Car& car : live.order) {
        place++;
        const auto driver = std::ranges::find(plan.drivers, car.code, &RacePlan::Driver::code);
        if (car.player || driver != plan.drivers.end())
            round.lines.push_back(
                {car.player ? std::string(kMe) : driver->id, place, car.out ? 0 : pointsFor(place), car.out});
    }
    Season then = *career.season;
    then.rounds[static_cast<std::size_t>(plan.round)] = std::move(round);

    const auto ofRace = [&](Objective::Kind kind) -> std::optional<double> {
        using Kind = Objective::Kind;
        switch (kind) {
        case Kind::PoleThreat:
        case Kind::QualifyPro:
            return live.grid ? std::optional<double>(*live.grid) : std::nullopt;
        case Kind::PodiumThreat:
        case Kind::Consistent:
            return live.place;
        case Kind::CleanRacer:
            return live.penalty > 0.0 ? 0.0 : 1.0;
        case Kind::LeadTheCharge:
            return live.lapsLed;
        case Kind::PutInTheWork:
            return live.laps > 0 ? js::round(100.0 * live.lapsDone / live.laps) : 0.0;
        case Kind::FastestLap:
            return live.fastestLap ? 1.0 : 0.0;
        }
        return std::nullopt;
    };
    LivePanel out;
    for (const Objective& objective : then.objectives)
        out.objectives.push_back({objective, ofRace(objective.kind), progressOf(objective, then)});
    const std::vector<Standing> standings = standingsOf(then);
    out.promoted = promotionPlaces(*series, then.race.grid);
    out.standing = placeOf(standings, kMe);
    out.points = standings.at(static_cast<std::size_t>(out.standing - 1)).points;
    if (live.stops > 0)
        out.stops = {live.stops, std::min(live.stopsMade, live.stops)};
    out.counts = then.secondScoring;
    return out;
}

} // namespace lcd::career
