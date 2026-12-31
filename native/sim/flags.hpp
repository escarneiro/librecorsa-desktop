#pragma once

#include "sim/dice.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <vector>

/// The flags of a race, and what the player may not do under them (the web's `yellow-passes.ts`, `vsc.ts`,
/// `blue-flags.ts`, and the yellow zones of its `ai-opponents.ts`). They know the cars only by their numbers.
namespace lcd {

enum class Yellow {
    None,
    Single,
    /// Somebody stands on the road or points the wrong way, or two are in the way close to each other
    Double
};

/// Where yellow flags are out: from well before each car that is in the way to a little past it
class YellowZones {
public:
    struct Danger {
        std::size_t car = 0;
        /// Metres along the lap
        double s = 0.0;
        /// It stands on the road, or points the wrong way
        bool grave = false;
    };
    struct Zone {
        std::size_t car = 0;
        double s = 0.0;
        bool isDouble = false;
        /// The cause of a double one has been there, or gone, for so long (s)
        double lasts = 0.0;
        double gone = 0.0;
    };

    void clear() { zones_.clear(); }
    /// @param dangers all of them, anew in each step
    /// @param length of the lap (m)
    void update(double seconds, std::span<const Danger> dangers, double length);
    /// @param except its own zone doesn't count
    Yellow at(double s, std::optional<std::size_t> except = {}) const;
    bool isOutFor(std::size_t car) const;
    const std::vector<Zone>& zones() const { return zones_; }

private:
    std::vector<Zone> zones_;
    double length_ = 1.0;
};

/// The virtual safety car: everybody goes on at a share of their own speed, and nobody passes. It comes out for
/// a wreck by the road, or when a double yellow lasts
class SafetyCar {
public:
    enum class Call {
        Out,
        /// It goes in some seconds after this
        Ending,
        In,
        // By the player: for too long, or still as it went in
        TooFast,
        TooFastAtEnd
    };
    struct Moment {
        double seconds = 0.0;
        /// Of the race (s)
        double now = 0.0;
        /// Not before a rolling start's green flag, and until the player has finished
        bool racing = true;
        /// The leader is near its last line
        bool closing = false;
        bool wreck = false;
        bool doubleYellow = false;
        /// The player's (m/s), and what its car should do there by itself (km/h)
        double speed = 0.0;
        double own = 180.0;
        /// The player drives, and not its autopilot
        bool judged = false;
    };

    /// @param dice for when it goes in
    std::vector<Call> update(const Moment& moment, Dice& dice);
    bool isOut() const { return stage_ != Stage::In; }

    struct Shown {
        bool ending = false;
        /// Seconds to spare, below 0 for too fast
        double spare = 0.0;
        /// Before anybody is judged (s)
        double grace = 0.0;
        /// How fast the player may go here (whole km/h)
        double speed = 0.0;

        bool operator==(const Shown&) const = default;
    };
    std::optional<Shown> shown() const;

private:
    enum class Stage { In, Out, Ending };
    void comeOut(double now);
    void judge(const Moment& moment, double allowed, std::vector<Call>& calls);

    Stage stage_ = Stage::In;
    double stageFor_ = 0.0;
    double endingFor_ = 0.0;
    double causeFor_ = 0.0;
    double notBefore_ = 0.0;
    double spare_ = 0.0;
    double grace_ = 0.0;
    double tooFastFor_ = 0.0;
    double letOff_ = 0.0;
    double allowed_ = 0.0;
    /// Since when there is racing (s), after a rolling start
    std::optional<double> greenAt_;
};

/// How fast a car may go behind the virtual safety car (m/s)
/// @param own what it should do there by itself (km/h)
double safetyCarSpeed(double own);
/// The same as a share
inline constexpr double kSafetyCarPace = 0.65;
inline constexpr double kSafetyCarFastest = 60.0;

/// The player passes somebody under yellow or behind the safety car: has to give the place back in time
class YellowPasses {
public:
    struct Rival {
        std::size_t car = 0;
        /// Metres since the line at the start
        double distance = 0.0;
        /// Anybody may pass it
        bool free = false;
        /// Its race is over: no place can be given back to it
        bool gone = false;
    };
    struct Call {
        enum class Kind { GiveBack, Returned, Penalty };
        Kind kind = Kind::GiveBack;
        std::size_t car = 0;
        bool isDouble = false;
        /// Of a penalty (s)
        double seconds = 0.0;
    };

    /// @param distance the player's
    /// @param judged the player drives and races. Otherwise it only looks who is ahead
    std::vector<Call> update(double seconds, double distance, std::span<const Rival> rivals, Yellow flag,
                             bool judged);
    /// Back by so many seconds: what was asked for since then never was
    void goBack(double seconds);
    bool owes(std::size_t car) const;
    bool owesAny() const { return !owed_.empty(); }

    struct Shown {
        std::size_t car = 0;
        bool isDouble = false;
        /// Time to do it in (s), and as a share
        double left = 0.0;
        double share = 0.0;

        bool operator==(const Shown&) const = default;
    };
    /// The first of them
    std::optional<Shown> shown() const;

private:
    struct Owed {
        std::size_t car = 0;
        bool isDouble = false;
        double since = 0.0;
        double behind = 0.0;
    };
    std::vector<std::size_t> ahead_;
    std::vector<Owed> owed_;
    bool knows_ = false;
};

/// The player is about to be lapped: has to let that car through
class BlueFlags {
public:
    struct Lapper {
        std::size_t car = 0;
        /// Behind the player along the road, up to a whole lap (m)
        double behind = 0.0;
        double speed = 0.0;
    };
    struct Call {
        std::size_t car = 0;
        /// 0 for a warning
        double seconds = 0.0;
    };

    void clear() { *this = {}; }
    /// @param lappers those who are half a lap ahead of the player or more, and race
    std::vector<Call> update(double seconds, std::span<const Lapper> lappers);

    struct Shown {
        std::size_t car = 0;
        /// Race control has warned the player
        bool warned = false;

        bool operator==(const Shown&) const = default;
    };
    /// The nearest
    std::optional<Shown> shown() const { return shown_; }
    /// So near behind that the flag comes out
    static bool shows(double behind, double speed);

private:
    struct Held {
        double seconds = 0.0;
        bool warned = false;
        double nextPenalty = 0.0;
    };
    std::map<std::size_t, Held> held_;
    std::optional<Shown> shown_;
};

} // namespace lcd
