#pragma once

#include "net/messages.hpp"
#include "net/result_book.hpp"
#include "net/steward/pit_judges.hpp"
#include "net/steward/race_calls.hpp"
#include "net/steward/steward.hpp"

#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd::net {

/// The stops that a race of so many laps can ask for; `rule` is the room's
int requiredStops(int rule, int laps, bool hasPitLane);

/// Race control of a room's race, on its host's computer: the steward's calls where the room has one, the
/// race director's orders, penalties served and missed, stops not made, and what all of it costs each car
/// (the host's part of the web's `MultiplayerRace`)
class RaceControl {
public:
    struct Rules {
        /// None where the room has no steward
        std::optional<Steward::Rules> steward{};
        bool penalties = true;
        int stops = 0;
    };
    RaceControl(const RaceStart& start, const Rules& rules);

    const Steward* steward() const { return steward_ ? &*steward_ : nullptr; }
    Steward* steward() { return steward_ ? &*steward_ : nullptr; }
    int stops() const { return stops_.required(); }

    /// @param present those who are in the room now
    /// @param now on the host's clock (ms)
    void setPresent(const std::set<std::string, std::less<>>& present, double now);
    void finished(const std::string& peer);
    /// The steward's calls up to now (ms)
    std::vector<Call> judge(double now);
    /// The pits: penalties served or missed, stops missed
    /// @param at of the race (s)
    /// @param cars those in the room
    std::vector<Call> watchPits(double at, double seconds, std::span<const CarInRace> cars);

    /// A director's order
    /// @param laps that car has done
    /// @param calls all that were made
    /// @param home it has finished
    std::optional<Call> order(const std::string& peer, const DirectorOrder& order, double at, int laps,
                              const RaceCalls& calls, bool home);
    /// A flag that is shown from now on
    void showed(const RaceFlagShown& flag) { flags_[flag.number] = flag.kind; }
    /// What a car's own computer found
    /// @param why "fcy", "vsc", "red" or "pass"
    std::optional<Call> breach(const std::string& peer, int flag, std::string_view why, double at, bool home);

    /// The car was put into its box: that is no visit
    void placeInPits(const std::string& peer);
    /// By the number of the penalty, the laps left to serve it in
    std::vector<RejoinRecord::ToServe> leftToServe(const std::string& peer, int laps) const;
    int stopsOf(std::string_view peer) const { return stops_.of(peer); }

    ResultBook::Called called(const std::string& peer) const;

private:
    Call& next(std::vector<Call>& out, CallKind kind, CallReason reason, const std::string& peer, double at);

    const std::set<std::string, std::less<>> grid_;
    const bool penalties_;
    std::optional<Steward> steward_;
    std::set<std::string, std::less<>> present_;
    PenaltyServing serving_;
    RequiredStops stops_;
    int count_ = 0;
    std::set<std::string, std::less<>> disqualified_;
    /// Given or taken back (s), by the number of the call
    std::map<int, std::pair<std::string, double>> time_;
    std::map<int, RaceFlagKind> flags_;
    std::map<std::string, int, std::less<>> breaches_;
};

} // namespace lcd::net
