#pragma once

#include "net/messages.hpp"

#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// What a room's host sees of everybody's visits to the pits: penalties served there and stops that the race
/// asks for (the web's `penalty-serving.ts` and `mandatory-stops.ts`)
namespace lcd::net {

/// The laps in which a penalty has to be served
inline constexpr int kLapsToServe = 3;
/// Each stop missed (s)
inline constexpr double kMissedStop = 30.0;

/// A car as the host sees it now
struct CarInRace {
    std::string peer;
    int laps = 0;
    /// (m/s)
    double speed = 0.0;
    bool inPits = false;
    bool finished = false;
    bool out = false;
};

/// Drive-throughs and stop-and-gos still to be served
class PenaltyServing {
public:
    struct Penalty {
        /// The call's
        int number = 0;
        /// `DriveThrough` or `StopGo`
        CallKind kind = CallKind::DriveThrough;
        /// To stand (s)
        double seconds = 0.0;
        /// The laps done when it has to be over
        int before = 0;
        bool entered = false;
        // Without a move (s): the longest time, and by now
        double stood = 0.0;
        double stands = 0.0;
    };
    struct Event {
        enum class Kind {
            Served,
            /// Not in its laps
            Missed,
            /// The flag came first: that many seconds instead
            Converted
        };
        Kind kind = Kind::Served;
        std::string peer;
        int number = 0;
        double seconds = 0.0;
    };

    /// The car was put in its box: it has to come out before a visit counts
    void placeInPits(const std::string& peer);
    /// @param laps it has done
    void give(const std::string& peer, int number, CallKind kind, double seconds, int laps);
    std::span<const Penalty> of(std::string_view peer) const;
    void clear(std::string_view peer) { open_.erase(std::string(peer)); }
    void clear(std::string_view peer, int number);
    std::vector<Event> update(std::span<const CarInRace> cars, double seconds);

private:
    std::map<std::string, std::vector<Penalty>, std::less<>> open_;
    std::set<std::string, std::less<>> in_;
    std::set<std::string, std::less<>> placed_;
};

/// The stops that a race asks of everybody
class RequiredStops {
public:
    explicit RequiredStops(int required) : required_(required) {}

    int required() const { return required_; }
    int of(std::string_view peer) const;
    void placeInPits(const std::string& peer) { placed_.insert(peer); }
    /// This visit served a penalty: nobody works on that car
    void servesPenalty(const std::string& peer) { serving_.insert(peer); }
    struct Missed {
        std::string peer;
        int stops = 0;
    };
    /// @returns who has finished without them
    std::vector<Missed> update(std::span<const CarInRace> cars, double seconds);

private:
    struct Visit {
        bool in = false;
        double stood = 0.0;
        double stands = 0.0;
        int made = 0;
        bool done = false;
    };
    const int required_;
    std::map<std::string, Visit, std::less<>> cars_;
    std::set<std::string, std::less<>> placed_;
    std::set<std::string, std::less<>> serving_;
};

} // namespace lcd::net
