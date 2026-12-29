#pragma once

#include "hud/race_tables.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

/// The podium after a race, over the circuit from the air (the web's `podium-board.ts`). UTF-8.
namespace lcd::hud {

struct PodiumBoard {
    struct Row {
        /// By `RaceState::Standing::car`
        std::size_t car = 0;
        bool player = false;
        int position = 0;
        /// The winner's time, the others' gaps, or how else it is
        std::string gap;
        ResultSheet::Row::Tone tone = ResultSheet::Row::Tone::Plain;

        bool operator==(const Row&) const = default;
    };
    /// Of the first three, those who finished
    std::vector<Row> podium;
    /// The fourth to the tenth, and the player if farther back
    std::vector<Row> rest;
    bool playerApart = false;
    struct Fastest {
        std::size_t car = 0;
        bool player = false;
        std::string lap;

        bool operator==(const Fastest&) const = default;
    };
    std::optional<Fastest> fastest;

    bool operator==(const PodiumBoard&) const = default;
};
/// @returns an empty one where none of the first three finished
PodiumBoard podiumBoard(std::span<const RaceResult> results, bool closed);

} // namespace lcd::hud
