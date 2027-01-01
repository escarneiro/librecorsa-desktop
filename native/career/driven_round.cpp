#include "career/driven_round.hpp"

#include "content/player_settings.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string_view>

namespace lcd::career {

namespace {

std::string codeOf(std::span<const std::string> codes, std::size_t car) {
    return car < codes.size() ? codes[car] : std::string();
}

/// By the web's names
std::string_view nameOf(const RaceIncidents::PlayerCall& call) {
    if (call.warning)
        return "contact_warning";
    switch (call.why) {
    case RaceFault::JumpStart:
    case RaceFault::BigJumpStart:
        return "jump_start";
    case RaceFault::PitSpeeding:
        return "pit_speeding";
    case RaceFault::MissedStops:
        return "pit_stop_missed";
    case RaceFault::MissedCompound:
        return "compound_rule_missed";
    case RaceFault::TrackLimits:
        return "track_limits";
    case RaceFault::Passed:
        return "yellow_overtake";
    case RaceFault::BlueFlag:
        return "blue_flag";
    case RaceFault::TooFast:
    case RaceFault::TooFastAtEnd:
        return "vsc_delta";
    case RaceFault::None:
    case RaceFault::Collision:
    case RaceFault::HitAhead:
    case RaceFault::MovedAcross:
    case RaceFault::Damage:
        break;
    default:
        // Those of a room's race control: a round has none
        break;
    }
    return "collision";
}

} // namespace

RaceSetup roundSetup(const RacePlan& plan, const PlayerSettings& own, std::string_view carClass) {
    PlayerSettings terms = own;
    terms.aiSkill = plan.skill;
    terms.race.length = "laps";
    terms.race.laps = plan.laps;
    terms.race.opponents = static_cast<double>(plan.drivers.size());
    terms.race.grid = "back";
    terms.race.aiGrid = "qualifying";
    terms.race.start = "standing";
    terms.race.aggression = "normal";
    terms.race.rulePreset = "auto";
    terms.race.trackLimits = "auto";
    terms.race.pitStops = plan.stops;
    terms.race.fuelUse = false;
    RaceSetup out = raceSetup(terms, carClass);
    out.damage = plan.damage;
    return out;
}

std::vector<DriverProfile> driversOf(const Career& career, const RacePlan& plan) {
    std::vector<DriverProfile> out;
    for (const RacePlan::Driver& driver : plan.drivers) {
        const Rival* rival = career.rival(driver.id);
        if (rival == nullptr)
            continue;
        std::uint32_t colour = 0;
        for (const char digit : rival->color.substr(std::min<std::size_t>(1, rival->color.size())))
            colour = colour * 16 +
                     static_cast<std::uint32_t>(digit <= '9' ? digit - '0' : (digit | 0x20) - 'a' + 10);
        out.push_back({.code = driver.code,
                       .colour = colour,
                       .pace = rival->pace(),
                       .aggression = rival->aggression,
                       .steadiness = rival->consistency});
    }
    return out;
}

RaceView viewOf(const RaceState& race, std::span<const std::string> codes) {
    RaceView out;
    switch (race.phase) {
    case RaceState::Phase::Lights:
        out.phase = RaceView::Phase::Lights;
        break;
    case RaceState::Phase::Racing:
        out.phase = RaceView::Phase::Racing;
        break;
    case RaceState::Phase::Finished:
        out.phase = RaceView::Phase::Finished;
        break;
    }
    out.lap = race.lap;
    out.place = static_cast<int>(race.position);
    out.laps = race.laps;
    out.virtualSafetyCar = race.safetyCar.has_value();
    for (const RaceState::Standing& it : race.order)
        out.cars.push_back({.code = codeOf(codes, it.car),
                            .player = it.player,
                            .lap = it.lap,
                            .last = it.last,
                            .out = it.out || it.disqualified,
                            .finished = it.finished,
                            .inPit = it.inPits});
    for (const RaceResult& it : race.results)
        out.results.push_back({.code = codeOf(codes, it.car),
                               .player = it.player,
                               .laps = it.laps,
                               .out = it.out || it.disqualified});
    for (const RaceState::Qualifier& it : race.qualifiers)
        out.qualifying.push_back({.player = it.player, .lap = it.lap});
    for (const RaceIncidents::PlayerCall& it : race.playerCalls)
        out.calls.push_back({.lap = it.lap, .reason = std::string(nameOf(it))});
    return out;
}

RaceOutcome outcomeOf(const RacePlan& plan, const RaceState& race, std::span<const std::string> codes,
                      const RoundTally::Result& tally) {
    RaceOutcome out;
    for (const RaceResult& it : race.results)
        out.lines.push_back({.code = codeOf(codes, it.car),
                             .player = it.player,
                             .place = static_cast<int>(out.lines.size()) + 1,
                             .out = it.out || it.disqualified,
                             .grid = static_cast<int>(it.grid) + 1,
                             .laps = it.laps,
                             .best = it.best,
                             .penalty = it.penalty});
    out.laps = plan.laps;
    out.lapsLed = tally.lapsLed;
    out.cleanLaps = tally.cleanLaps;
    out.meanPlace = tally.meanPlace;
    out.incidents = tally.incidents;
    out.realism = tally.realism;
    return out;
}

LiveRound liveOf(const Career& career, const RacePlan& plan, const RaceState& race,
                 std::span<const std::string> codes, const RoundTally::Live& tally) {
    LiveRound out;
    std::optional<double> best;
    const RaceState::Standing* me = nullptr;
    for (const RaceState::Standing& it : race.order) {
        out.order.push_back(
            {.code = codeOf(codes, it.car), .player = it.player, .out = it.out || it.disqualified});
        if (it.best && (!best || *it.best < *best))
            best = it.best;
        if (it.player)
            me = &it;
    }
    const auto qualified = std::ranges::find_if(race.qualifiers, &RaceState::Qualifier::player);
    // Without qualifying a round starts from the back
    if (qualified != race.qualifiers.end())
        out.grid = static_cast<int>(qualified - race.qualifiers.begin()) + 1;
    else if (race.qualifiers.empty() && career.season)
        out.grid = career.season->race.grid;
    out.place = static_cast<int>(race.position);
    out.laps = race.laps.value_or(plan.laps);
    out.lapsDone = tally.lapsDone;
    out.lapsLed = tally.lapsLed;
    out.cleanLaps = tally.cleanLaps;
    out.incidents = tally.incidents;
    out.stops = plan.stops;
    if (me != nullptr) {
        out.fastestLap = me->best.value_or(0.0) > 0.0 && *me->best <= *best;
        out.penalty = me->penalty;
        out.stopsMade = me->stops;
    }
    return out;
}

std::optional<Championship> championshipAfter(const Season& before, const RacePlan& plan,
                                              std::span<const RaceResult> results,
                                              std::span<const std::string> codes, bool closed) {
    // As far down as anybody scores
    constexpr std::size_t kListed = 10;
    const auto mine = std::ranges::find_if(results, &RaceResult::player);
    if (mine == results.end())
        return std::nullopt;
    const auto lost = [](const RaceResult& it) { return it.out || it.disqualified; };
    const std::vector<Standing> standings = standingsOf(before);
    std::map<std::string, int> totals;
    for (const Standing& it : standings)
        totals[it.who] = it.points;
    Championship out;
    bool settled = true;
    for (std::size_t i = 0; i < results.size(); i++) {
        const RaceResult& it = results[i];
        const auto rival = std::ranges::find(plan.drivers, codeOf(codes, it.car), &RacePlan::Driver::code);
        const int points = lost(it) ? 0 : pointsFor(static_cast<int>(i) + 1);
        if (it.player)
            out.points = points;
        if (it.player || rival != plan.drivers.end())
            totals[it.player ? std::string(kMe) : rival->id] += points;
        settled = settled && (i >= kListed || it.time || lost(it));
    }
    out.total = totals[std::string(kMe)];
    int ahead = 0;
    bool level = false;
    for (const auto& [who, points] : totals)
        if (who != kMe) {
            ahead += points > out.total ? 1 : 0;
            level = level || points == out.total;
        }
    if ((closed || settled) && !level)
        out.place = ahead + 1;
    if (plan.round > 0)
        out.was = placeOf(standings, kMe);
    return out;
}

} // namespace lcd::career
