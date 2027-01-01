#pragma once

#include "net/messages.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// The flags that a room's race director shows over the whole race, and how each car judges itself under them
/// (the web's `race-flags.ts`)
namespace lcd::net {

/// To drive at most on the way back to the pits (km/h)
inline constexpr int kRedLimit = 80;

/// How the flag stands at a moment of the race
struct FlagNow {
    RaceFlagKind kind = RaceFlagKind::Green;
    /// Green was called and comes in so long (s)
    std::optional<double> greenIn{};
    std::optional<int> limitKmh{};
    double since = 0.0;

    bool isNeutral() const {
        return kind == RaceFlagKind::FullCourseYellow || kind == RaceFlagKind::VirtualSafetyCar ||
               kind == RaceFlagKind::Red;
    }
};
FlagNow flagNow(const std::optional<RaceFlagShown>& flag, double now);

/// What the host shows when a director asks for it; nothing where that changes nothing
/// @param leaderLaps done
std::optional<RaceFlagShown> nextFlag(const std::optional<RaceFlagShown>& flag, const FlagOrder& order,
                                      const std::string& race, double now, double leaderLaps);

/// Whether this player's car is too fast under the flag
class FlagJudge {
public:
    void set(const std::optional<RaceFlagShown>& flag);
    const std::optional<RaceFlagShown>& flag() const { return flag_; }

    struct Moment {
        double seconds = 0.0;
        /// Of the race (s)
        double now = 0.0;
        /// (m/s)
        double speed = 0.0;
        /// The car's own racing speed there (km/h)
        double own = 0.0;
        bool inPits = false;
        bool judged = false;
    };
    /// @returns whether it has been for too long
    bool update(const Moment& moment);

    struct Shown {
        FlagNow flag;
        /// Behind the virtual safety car: to spare, below 0 for too fast (s)
        std::optional<double> spare{};
        /// How fast it may go here (km/h)
        std::optional<double> speed{};
        /// Before anybody is judged (s)
        double grace = 0.0;
        bool tooFast = false;
    };
    const Shown& shown() const { return shown_; }

private:
    std::optional<RaceFlagShown> flag_{};
    double spare_ = 0.0;
    double tooFastFor_ = 0.0;
    double letOff_ = 0.0;
    Shown shown_;
};

/// Places that this player's car takes under it, and has to give back
class FlagPasses {
public:
    struct Other {
        std::size_t car = 0;
        /// In the race (m)
        double distance = 0.0;
        double speed = 0.0;
        bool inPits = false;
        /// Nobody to pass any more
        bool out = false;
    };
    struct Moment {
        double now = 0.0;
        FlagNow flag;
        /// The flag's here (m/s)
        double pace = 0.0;
        double distance = 0.0;
        bool inPits = false;
        bool judged = false;
    };
    struct Owed {
        std::size_t car = 0;
        /// (s)
        double until = 0.0;
    };
    /// @returns those that weren't given back in time
    std::vector<Owed> update(const Moment& moment, std::span<const Other> others);
    /// The car was put somewhere else
    void clear() { *this = {}; }
    std::optional<Owed> first() const;

private:
    std::set<std::size_t> ahead_;
    std::vector<Owed> owed_;
};
/// The time to give one back in (s)
inline constexpr double kGiveBack = 15.0;

} // namespace lcd::net
