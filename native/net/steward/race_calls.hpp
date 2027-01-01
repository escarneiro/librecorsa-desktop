#pragma once

#include "net/messages.hpp"
#include "sim/race_incidents.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd::net {

/// All that race control and the race's director have called, as each computer in the race keeps it: whom
/// everybody drives through, who is out, what this player has to serve and is told (the web's
/// `steward-client.ts`, and the calls in its `MultiplayerRace`)
class RaceCalls {
public:
    /// @param own this player's id
    /// @param seesAll they have no car in it, and are told of everybody
    RaceCalls(std::string own, bool seesAll, std::span<const std::string> ghosts)
        : own_(std::move(own)), seesAll_(seesAll), ghosts_(ghosts.begin(), ghosts.end()) {}

    /// @param now of the race (s)
    /// @param laps this player has done
    /// @param replay made before this computer came: nothing happens by it any more
    /// @returns whether it is a new one
    bool take(const Call& call, double now, int laps, bool replay);

    bool isGhost(std::string_view peer, double now) const;
    bool isOut(std::string_view peer) const { return out_.contains(peer); }
    bool isDisqualified(std::string_view peer) const { return disqualified_.contains(peer); }
    /// This player's car has to go to its box: told once
    bool takeToPits() { return std::exchange(toPits_, false); }

    /// In the order in which they were made
    std::vector<Call> all() const;
    /// A car's penalties that can still be taken back
    std::vector<Call> open(std::string_view peer) const;
    /// Drive-throughs and stop-and-gos that nobody has served yet
    std::vector<Call> toServe() const;

    struct OwnPenalty {
        CallKind kind = CallKind::DriveThrough;
        double seconds = 0.0;
        /// The laps done when it has to be over
        int before = 0;
    };
    /// This player's still to be served, by their numbers
    const std::map<int, OwnPenalty>& ownToServe() const { return mine_; }
    /// As the host has them
    /// @param before by the call's number
    void setBefore(const std::map<int, int>& before);

    /// What the player reads now, the newest first
    /// @param numberOf a car's in `RaceState`; none for one that isn't known
    std::vector<RaceCall>
    told(double now, const std::function<std::optional<std::size_t>(const std::string&)>& numberOf) const;

private:
    std::set<int> settled() const;

    const std::string own_;
    const bool seesAll_;
    const std::set<std::string, std::less<>> ghosts_;
    std::map<std::string, double, std::less<>> ghostUntil_;
    std::set<std::string, std::less<>> out_;
    std::set<std::string, std::less<>> disqualified_;
    bool toPits_ = false;
    std::map<int, Call> calls_;
    std::map<int, OwnPenalty> mine_;
    struct Told {
        Call call;
        double at = 0.0;
    };
    std::vector<Told> told_;
};

} // namespace lcd::net
