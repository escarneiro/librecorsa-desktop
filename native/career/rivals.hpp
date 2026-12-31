#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <vector>

/// A career's drivers (the web's `rivals.ts`): made up from its seed, each with a pace and a temper that stay
namespace lcd::career {

struct Rival {
    std::string id;
    std::string first;
    std::string last;
    /// Three letters for the timing
    std::string code;
    /// In its place where the player has the same
    std::string otherCode;
    int number = 0;
    /// "#rrggbb"
    std::string color;
    /// How quick beside the others, from 0 to 1
    double rating = 0.0;
    /// From waiting for a clear gap (-1) to lunging late (+1)
    double aggression = 0.0;
    double consistency = 0.0;
    /// The save's own members that this version doesn't know, as JSON
    std::string other{};

    /// The one to race under against that player
    const std::string& codeAgainst(const std::string& playerCode) const;
    /// Before the field's skill
    double pace() const;

    bool operator==(const Rival&) const = default;
};

/// The 48 of a career, always the same for its seed
std::vector<Rival> makeRivals(std::int64_t seed);

/// A season's others, by id: those carried over, then new faces, then any
std::vector<std::string> drawGrid(std::span<const Rival> pool, int size, std::span<const std::string> carried,
                                  const std::set<std::string, std::less<>>& used, std::uint32_t seed);

} // namespace lcd::career
