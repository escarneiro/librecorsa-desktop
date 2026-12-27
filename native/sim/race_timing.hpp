#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

/// The gaps between the cars of a race, as times at the same place of the road (the web's `GapTimer`,
/// `SplitTimer` and `PlayerSplits` in `race-session.ts`)
namespace lcd {

struct Racer;

/// How far each car is behind the first one that came by
class GapTimer {
public:
    /// @param step metres between the places where it looks
    explicit GapTimer(double step) : step_(step) {}

    void clear();
    void pass(double now, double distance);
    /// Seconds since the first car was at this distance
    /// @param speed the car's that is there now
    double behindFirst(double now, double distance, double speed) const;

private:
    double step_;
    std::unordered_map<int, double> firstAt_;
    std::deque<int> inOrder_;
};

/// When each car came by the places of the lap
class SplitTimer {
public:
    /// @param cars by their numbers from 0
    void start(std::size_t cars) { cars_.assign(cars, {}); }
    void pass(std::size_t car, double now, double distance);
    /// None before the car was there, or long after
    std::optional<double> timeAt(std::size_t car, double distance) const;
    /// Seconds since another car was where this one is
    std::optional<double> gap(double now, std::size_t ahead, double distance) const;

private:
    struct Passed {
        bool seen = false;
        std::unordered_map<int, double> at;
        /// The farthest it came, and when; and when it was last looked at
        double farthest = 0.0;
        double then = 0.0;
        double last = 0.0;
    };
    std::vector<Passed> cars_;
};

struct Split {
    std::size_t car = 0;
    /// Seconds, and how much that has grown in the last few
    double gap = 0.0;
    std::optional<double> grew{};
};
struct Splits {
    std::optional<Split> ahead{};
    std::optional<Split> behind{};
};

/// The player's gaps to those next to it in the order
class PlayerSplits {
public:
    void clear() { history_.clear(); }
    /// @param ordered with the player's car
    /// @returns nothing once it has finished
    Splits look(const SplitTimer& timer, double now, std::span<const Racer> ordered);

private:
    struct Then {
        double now = 0.0;
        Splits splits;
    };
    std::deque<Then> history_;
};

} // namespace lcd
