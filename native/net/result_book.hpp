#pragma once

#include "net/messages.hpp"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lcd::net {

/// The official result of a race in a room, kept by its host: each car tells its finish once, and the result
/// is final when everybody is in, or some time after the first (the web's `official-result.ts`; what race
/// control adds to it comes with 11.10). Times are the race's own (ms) where nothing else is said
class ResultBook {
public:
    explicit ResultBook(const RaceStart& start);

    enum class Refusal {
        None,
        OtherRace,
        NotOnGrid,
        Closed,
        /// Nothing was heard of that car in the race
        Unseen,
        LapCount,
        /// The first one home, but not over the whole distance
        TooShort,
        BeforeTime,
        TooFast,
        InTheFuture
    };
    struct Check {
        /// No lap of this race is faster (s)
        double shortestLap = 0.0;
        /// Of the race, by the keeper's clock (s)
        double now = 0.0;
        bool seen = false;
    };
    Refusal problem(std::string_view peer, const Finished& finish, const Check& check) const;
    /// The first one of a car stands
    bool add(const std::string& peer, const Finished& finish, double now);
    bool has(std::string_view peer) const { return finishes_.contains(peer); }
    bool anyFinished() const { return first_.has_value(); }

    /// None before the first finish, or once it is final
    std::optional<double> closesAt() const;
    bool due(double now) const;
    void close() { final_ = true; }
    bool isFinal() const { return final_; }

    /// The car won't come home
    bool retire(const std::string& peer);

    /// How far a car has come that is still out
    struct Progress {
        /// m
        double distance = 0.0;
        int laps = 0;
    };
    Result result(const std::function<std::optional<Progress>(const std::string&)>& progress) const;

private:
    bool onGrid(std::string_view peer) const;

    std::string race_;
    std::vector<std::string> grid_;
    /// The most that a finish may be over
    int laps_ = 0;
    /// Of a race over a time (s)
    std::optional<double> time_;
    std::map<std::string, Finished, std::less<>> finishes_;
    std::optional<double> first_;
    /// After the first
    double closesAfter_;
    bool final_ = false;
    std::set<std::string, std::less<>> retired_;
};

} // namespace lcd::net
