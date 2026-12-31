#pragma once

#include "career/career.hpp"

#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// What a career's round tells of the player's driving (the web's `round-tally.ts`), from the race as it
/// goes. Changes nothing in it
namespace lcd::career {

/// The race at one moment, as far as this reads it
struct RaceView {
    enum class Phase { Lights, Racing, Finished };

    struct Car {
        std::string code;
        bool player = false;
        int lap = 0;
        /// The last whole one (ms)
        std::optional<double> last{};
        /// Broken down or disqualified
        bool out = false;
        bool finished = false;
        bool inPit = false;
    };
    struct Result {
        std::string code;
        bool player = false;
        std::optional<int> laps{};
        /// Without a place
        bool out = false;
    };
    struct Qualified {
        bool player = false;
        std::optional<double> lap{};
    };
    /// What race control called on the player, and on which lap
    struct Call {
        int lap = 0;
        /// "contact_warning", or a penalty's reason by the web's names
        std::string reason;
    };

    Phase phase{};
    /// Of the player
    int lap = 0;
    int place = 0;
    std::optional<int> laps{};
    bool virtualSafetyCar = false;
    std::vector<Car> cars{};
    /// Once the player has finished
    std::vector<Result> results{};
    std::vector<Qualified> qualifying{};
    std::vector<Call> calls{};
};

/// Of the player's laps, by number: one for each strike and each trip off the road, and those that the
/// autopilot drove any of
struct LapMarks {
    std::vector<int> strikes{};
    std::vector<int> off{};
    std::vector<int> autopilot{};
};

class RoundTally {
public:
    struct Result {
        int lapsLed = 0;
        std::optional<double> meanPlace{};
        int cleanLaps = 0;
        int incidents = 0;
        std::optional<int> realism{};
        int lapsDone = 0;
        RacePace pace{};
    };
    struct Live {
        int lapsDone = 0;
        int cleanLaps = 0;
        int incidents = 0;
        int lapsLed = 0;
    };

    /// The race has begun anew. The grid was won at the realism seen so far, which stays
    void restart();
    /// @param realism the level now, by its place in `kRealismOrder`
    /// @param laps where the race doesn't say
    void see(const RaceView& race, int realism, int laps);
    /// Also during qualifying. Nothing more after the flag
    void seeRealism(int realism);

    std::optional<int> realism() const { return realism_; }

    Result result(const RaceView& race, const LapMarks& marks, double qualifyingBase = 1.0) const;
    /// So far; the lap under way isn't judged yet
    Live live(std::span<const RaceView::Call> calls, const LapMarks& marks) const;

private:
    struct Laps {
        int lap = 0;
        /// By lap (ms)
        std::map<int, double> times{};
        /// In the pits, or behind the virtual safety car
        std::set<int> spoiled{};
        bool out = false;
        bool finished = false;
    };
    void seeCars(const RaceView& race);

    int lap_ = 0;
    int led_ = 0;
    /// At the end of each lap
    std::vector<int> places_;
    bool flag_ = false;
    std::optional<int> realism_;
    Laps player_;
    std::map<std::string, Laps> others_;
    bool playerSeen_ = false;
};

} // namespace lcd::career
