#pragma once

#include "net/messages.hpp"
#include "net/steward/car_history.hpp"
#include "net/steward/driving_standards.hpp"
#include "net/steward/road_moderation.hpp"
#include "sim/flags.hpp"

#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd::net {

/// A car that hits others again races on as one that everybody goes through: longer than any race (s)
inline constexpr double kGhostForGood = 86'400.0;

/// Judges the driving in a race between people, on its host's computer: from every car's own packets and from
/// what they say of touches (the web's `race-steward.ts`, as a room's host runs it). It makes calls and
/// counts what they cost
class Steward {
public:
    struct Rules {
        /// Of the lap (m)
        double lap = 0.0;
        /// Nobody touches anybody in the opening lap, or ever
        bool openingTruce = false;
        bool noTouches = false;
        /// On the host's clock (ms)
        double startsAt = 0.0;
    };
    Steward(std::string race, std::span<const std::string> grid, const Rules& rules);

    /// Judged, so that the blame lands on the right car, but never called: the computer's drivers
    void setExempt(std::span<const std::string> peers) { exempt_ = {peers.begin(), peers.end()}; }

    // Times are on the host's clock (ms)

    void hear(std::string_view peer, const CarPacket& packet, double arrival);
    /// @param closing (m/s)
    void report(std::string_view from, std::string_view other, double at, double closing, double now);
    void left(std::string_view peer, double now);
    void back(std::string_view peer);
    /// Nothing that it does from here on is judged
    void finished(std::string_view peer);
    /// @returns what is to be told, the oldest first
    std::vector<Call> tick(double now);

    // Of a car, by what was called
    double penalty(std::string_view peer) const;
    bool isDisqualified(std::string_view peer) const;
    bool isRemoved(std::string_view peer) const;

private:
    static constexpr double kNever = -std::numeric_limits<double>::infinity();
    struct Car {
        std::string peer;
        CarHistory history;
        RoadModeration moderation;
        bool finished = false;
        std::optional<double> goneAt;
        double penalty = 0.0;
        int collisions = 0;
        int warnings = 0;
        int weaves = 0;
        bool disqualified = false;
        bool removed = false;
        double ghostUntil = kNever;
        BlueFlags blue;

        bool isOut() const { return disqualified || removed; }
    };
    struct Touch {
        /// The one that said so first
        std::size_t car = 0;
        std::size_t other = 0;
        double at = 0.0;
        double closing = 0.0;
    };
    using Pair = std::pair<std::size_t, std::size_t>;

    std::optional<std::size_t> find(std::string_view peer) const;
    bool isExempt(const Car& car) const { return exempt_.contains(car.peer); }
    bool onOpeningLap(const Car& car, double at) const;
    double raceTime(double at) const;
    void decide(const Touch& touch, std::vector<Call>& out);
    void judgeBlue(double at, std::vector<Call>& out);
    void countSecond(double now, std::vector<Call>& out);
    void judgeWeaving(std::span<const std::size_t> live, double now, std::vector<Call>& out);
    void moderate(Car& car, std::vector<Call>& out);
    /// @param call without its number
    void give(Car& car, Call call, double at, std::vector<Call>& out);

    const std::string race_;
    const Rules rules_;
    std::vector<Car> cars_;
    std::set<std::string, std::less<>> exempt_;
    BrakeMap braking_;
    std::vector<Touch> open_;
    std::map<Pair, double> decided_;
    std::map<Pair, double> weaved_;
    /// Made between two ticks
    std::vector<Call> waiting_;
    int calls_ = 0;
    double second_ = 0.0;
    double now_ = kNever;
    double blueAt_ = kNever;
    std::optional<double> blueFrom_;
};

} // namespace lcd::net
