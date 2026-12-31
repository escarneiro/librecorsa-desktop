#pragma once

#include "career/objectives.hpp"

#include <optional>
#include <string>
#include <vector>

/// A round under way as it stands (the web's `live-round.ts`), for the pause menu: the season as if the race
/// ended now
namespace lcd::career {

struct LiveRound {
    struct Car {
        std::string code;
        bool player = false;
        bool out = false;
    };
    /// As they run
    std::vector<Car> order{};
    std::optional<int> grid{};
    int place = 0;
    int laps = 0;
    int lapsDone = 0;
    int lapsLed = 0;
    bool fastestLap = false;
    double penalty = 0.0;
    int stops = 0;
    int stopsMade = 0;
    int cleanLaps = 0;
    int incidents = 0;
};

struct LivePanel {
    struct Aim {
        Objective objective{};
        /// This race's own part; none before there is a grid
        std::optional<double> race{};
        ObjectiveProgress season{};
    };
    std::vector<Aim> objectives{};
    int promoted = 0;
    int standing = 0;
    int points = 0;
    /// Asked for and made; none where the race asks for none
    std::optional<std::pair<int, int>> stops{};
    /// Clean laps and incidents count in the second scoring only
    bool counts = false;
};
/// None when that round isn't open
std::optional<LivePanel> livePanel(const Career& career, const RacePlan& plan, const LiveRound& live);

} // namespace lcd::career
