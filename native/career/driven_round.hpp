#pragma once

#include "career/career.hpp"
#include "career/live_round.hpp"
#include "career/round_tally.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/race.hpp"
#include "sim/race_setup.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {
struct PlayerSettings;
}

/// Between a career and the race that is driven for it: what the race is to be, and what came of it
namespace lcd::career {

/// The round's own terms over the player's, which leave only how the car is held at the start
/// @param carClass of the season's car
RaceSetup roundSetup(const RacePlan& plan, const PlayerSettings& own, std::string_view carClass);
/// The round's rivals, in the order of its plan
std::vector<DriverProfile> driversOf(const Career& career, const RacePlan& plan);

/// The race as the round's account reads it
/// @param codes the others' in their order, then the player's
RaceView viewOf(const RaceState& race, std::span<const std::string> codes);
RaceOutcome outcomeOf(const RacePlan& plan, const RaceState& race, std::span<const std::string> codes,
                      const RoundTally::Result& tally);
LiveRound liveOf(const Career& career, const RacePlan& plan, const RaceState& race,
                 std::span<const std::string> codes, const RoundTally::Live& tally);

/// What a round does to the player's championship, before it is filed (the web's `boardChampionship`)
struct Championship {
    /// Scored in it, and with it
    int points = 0;
    int total = 0;
    /// None while somebody in the points still drives, or when level with another
    std::optional<int> place{};
    /// Before it; none in the first round
    std::optional<int> was{};

    bool operator==(const Championship&) const = default;
};
/// @param before the season's, without this round
/// @param closed the results don't change any more
std::optional<Championship> championshipAfter(const Season& before, const RacePlan& plan,
                                              std::span<const RaceResult> results,
                                              std::span<const std::string> codes, bool closed);

} // namespace lcd::career
