#pragma once

#include "sim/car_contact.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

/// Touches between players in a room (the web's `mp-contact.ts`, `contact-guard.ts` and
/// `online-contacts.ts`). Each computer moves only its own car, against where the others' are now: the other
/// side does the same. Two that judge a moment differently give a one-sided touch, so every rule here leans
/// one way: moved is whoever caused the danger
namespace lcd {

/// Closer than this two centres may be touching (m)
inline constexpr double kClearApart = 6.0;

/// Whether this player's car lets the others through, for everybody's good: just put down, in the pits, in a
/// menu, or with nobody at the wheel. The others are told
class OwnSafety {
public:
    enum class Why { None, JustPut, Pits, Paused, Away };

    struct Now {
        /// By any clock (s)
        double now = 0.0;
        /// Since the last time
        double seconds = 0.0;
        /// Also a menu, or a replay
        bool paused = false;
        bool inPits = false;
        /// m/s
        double speed = 0.0;
        /// Somebody steers or has a pedal down
        bool driven = false;
        /// Before the lights
        bool heldOnGrid = false;
        /// To the nearest other player's car (m)
        double nearest = 1e300;
    };
    /// It was put somewhere
    void put(double now);
    /// On a grid, where each has its place
    void clear();
    Why update(const Now& it);

private:
    double until_ = -1e300;
    bool overlaps_ = false;
    double away_ = 0.0;
};

/// A car as fair play looks at it
struct GuardBody {
    GroundPoint at;
    /// m/s
    GroundPoint velocity;
    /// None: nobody knows, and it counts as braking
    std::optional<double> brake;
};

/// Whether this player's own car is a danger: nearly standing, against the traffic or off the road
class OwnHazard {
public:
    struct Now {
        /// m/s
        double speed = 0.0;
        /// Along the lap (m)
        double s = 0.0;
        double lapLength = 0.0;
        bool offTrack = false;
        /// What the car usually does here (m/s), only asked for a slow one
        std::function<std::optional<double>()> usual;
    };
    void update(double seconds, const Now& it);

    /// The others are told, a little before and a little longer than it lets them through
    bool told() const { return told_; }
    bool lets() const { return lets_; }

private:
    double cause_ = 0.0;
    double clear_ = 0.0;
    std::optional<double> s_;
    double along_ = 0.0;
    bool told_ = false;
    bool lets_ = false;
};

/// This player's car and another: who drives into the other far too fast goes through it
class PairGuard {
public:
    /// @returns whether they are kept apart. A new pair is, until it is first seen clear
    bool update(const GuardBody& own, const GuardBody& other, bool ownLets, bool otherIsHazard);
    bool rammed() const { return rammed_; }

private:
    bool apart_ = true;
    bool rammed_ = false;
};

/// Fair play over an open race
class ContactGuard {
public:
    OwnHazard own;

    bool keepsApart(const std::string& peer, const GuardBody& own, const GuardBody& other,
                    bool otherIsHazard);
    bool rammed(std::string_view peer) const;

private:
    std::map<std::string, PairGuard, std::less<>> pairs_;
};

/// As the first lap's truce ends, two cars that are inside each other stay so until they have parted
class ClearHold {
public:
    bool holds(const std::string& peer, GroundPoint own, GroundPoint other);

private:
    std::set<std::string, std::less<>> clear_;
};

/// A lapped car and the one that laps it go through each other while they are close: neither can hold the
/// other up (the web's `lapped-ghost.ts`)
class LappedPairs {
public:
    /// @param a, b their distances in the race (m)
    bool lets(const std::string& first, double a, const std::string& second, double b, double lap);

private:
    std::set<std::pair<std::string, std::string>> on_;
};

/// The first lap's truce: to the line, or 6 km into a longer lap
/// @param distance in the race (m), negative on the grid
bool inOpeningTruce(double distance, double lapLength);
/// 3, 2, 1 before it ends; none earlier, nor after it
std::optional<int> truceCountdown(double distance, double speed, double lapLength);

struct TouchRules {
    /// A room without touches
    bool ghosts = false;
    /// This car lets all through (OwnSafety)
    bool ownLets = false;

    struct Other {
        bool ready = true;
        bool silent = false;
        bool faltering = false;
        /// It says that it lets all through
        bool hazard = false;
        bool inPits = false;
    };
    struct Race {
        /// It is in the same race
        bool same = false;
        bool racing = false;
        /// One of the two has finished
        bool finished = false;
        /// No truce between them
        bool open = false;
        bool keptApart = false;
        bool rammed = false;
    };
};
struct TouchVerdict {
    bool solid = false;
    /// Drawn see-through
    bool ghost = false;

    bool operator==(const TouchVerdict&) const = default;
};
TouchVerdict judgeTouch(const TouchRules& rules, const TouchRules::Other& other,
                        const std::optional<TouchRules::Race>& race);

/// Its own half of a touch, for this player's car; none if they don't touch. Softly, as the other one's place
/// is only foreseen
/// @param seconds of this picture, as it is parted from the other no faster than some
std::optional<Shove> shoveFrom(const ContactBody& own, const ContactBody& other, double seconds);

} // namespace lcd
