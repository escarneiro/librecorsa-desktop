#pragma once

#include "career/career.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// What a career tells the show before a round: the series, the race's terms, who takes part and the
/// championship as it stands; of a test day, the car and the lap to aim at (the web's `show-context.ts`, and
/// `showContextOf` of `useCareerDrive.ts`)
namespace lcd::career {

struct ShowDriver {
    std::string code;
    std::string first;
    std::string last;
    /// The player has none
    std::optional<int> number{};
    /// "#rrggbb"
    std::string colour;
    bool player = false;

    bool operator==(const ShowDriver&) const = default;
};
/// A last name that is a number belongs to the first: "Driver 7" is one name
struct ShownName {
    std::string first;
    std::string last;

    static ShownName of(const ShowDriver& driver);
    bool operator==(const ShownName&) const = default;
};
/// The player's name as the show has it: its last word is the surname, unless it has no letters
ShowDriver showPlayer(std::string_view name, std::string code, std::string colour);

struct ShowContext {
    std::string series;
    int round = 0;
    int rounds = 0;
    int laps = 0;
    int stops = 0;
    /// Minutes; 0 where the grid is set by pace
    int qualifying = 0;
    /// In the race's order, `RaceState::Standing::car`: the player last. On a test day the player alone
    std::vector<ShowDriver> drivers{};
    struct Standing {
        int place = 0;
        std::string code;
        int points = 0;
        bool player = false;

        bool operator==(const Standing&) const = default;
    };
    /// Before the round
    std::vector<Standing> standings{};
    Conditions conditions{};
    bool test = false;

    const ShowDriver* driver(std::string_view code) const;
    /// There is a championship to show: not before the first round, nor on a test day
    bool hasStandings() const;
    /// Who takes part, for the qualifying's list: as they stand, or the player and then by their numbers
    std::vector<ShowDriver> field() const;
};
/// @param player showPlayer's
ShowContext showOf(const Career& career, const RacePlan& plan, const Conditions& conditions,
                   ShowDriver player);
ShowContext showOfTestDay(const Season& season, int round, const Conditions& conditions, ShowDriver player);

} // namespace lcd::career
