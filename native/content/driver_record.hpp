#pragma once

#include "sim/race_order.hpp"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// What the player has done over all sessions: the last races (race-history.ts) and the totals
/// (driver-stats.ts), each written as the web keeps it in the browser
namespace lcd {

/// So many races are kept
inline constexpr std::size_t kRacesKept = 50;

struct RaceRecord {
    /// Its result is written again as it firms up, under the same one
    std::string id;
    /// The player's flag, ms since 1970
    double at = 0.0;
    std::string trackId;
    std::string carId;
    /// "ai_race", or one of the web's online ones
    std::string kind = "ai_race";
    /// 1 for the front, none if it isn't known
    std::optional<double> grid{};
    /// None for who didn't reach the flag
    std::optional<double> finish{};
    double field = 0.0;
    /// ms
    std::optional<double> best{};
    /// With the penalties (s)
    std::optional<double> time{};
    double penalty = 0.0;
    /// Nothing of it changed any more
    bool closed = false;

    bool operator==(const RaceRecord&) const = default;
};

/// The kept races, the newest first; what isn't one is left out
std::vector<RaceRecord> readRaces(std::string_view json);
std::string racesText(const std::vector<RaceRecord>& races);
/// In the place of the one with its id, else first; the oldest go
void keepRace(std::vector<RaceRecord>& races, RaceRecord race);
/// What a race's result says of the player's own, but for what the result doesn't know (id, at, trackId,
/// carId). None without the player in it
std::optional<RaceRecord> raceRecordOf(std::span<const RaceResult> results, bool closed);
/// The player's best lap is the fastest of all, or as fast
bool playerHasFastest(std::span<const RaceResult> results);
/// + for places won, none when one isn't known
std::optional<double> placesGained(const RaceRecord& race);

/// The totals (`DriverStats`)
struct DriverStats {
    /// By id, in the order they came; s
    using Times = std::vector<std::pair<std::string, double>>;
    struct Counted {
        std::string id;
        std::optional<double> finish{};
        bool fastest = false;

        bool operator==(const Counted&) const = default;
    };

    /// s and m
    double driven = 0.0;
    double distance = 0.0;
    double races = 0.0;
    double finishes = 0.0;
    double wins = 0.0;
    double podiums = 0.0;
    double fastestLaps = 0.0;
    /// The places at the flag added up
    double finishSum = 0.0;
    Times cars{};
    Times tracks{};
    /// What the last races added, the newest first: a result that comes again takes the place of it
    std::vector<Counted> counted{};

    void addTime(double seconds, const std::string& carId, const std::string& trackId);
    void addRace(const RaceRecord& race, bool fastest);
    /// None before the first
    std::optional<double> averageFinish() const;

    bool operator==(const DriverStats&) const = default;
};
/// None for anything else than totals
std::optional<DriverStats> readStats(std::string_view json);
std::string statsText(const DriverStats& stats);
/// What the kept races say, for who has raced before there were totals
DriverStats statsOf(const std::vector<RaceRecord>& races);
/// The id with the most; "" for none
std::string mostDriven(const DriverStats::Times& times);

/// Both in files of their own in a folder. What can't be read counts as nothing
class DriverRecord {
public:
    explicit DriverRecord(const std::filesystem::path& folder);

    const std::vector<RaceRecord>& races() const { return races_; }
    const DriverStats& stats() const { return stats_; }

    /// Driven for so long; less than a second isn't driving
    void drove(double seconds, const std::string& carId, const std::string& trackId);
    /// A lap of so many metres. Written with what comes next
    void drove(double metres);
    /// A race's result, also when it comes again
    void raced(const RaceRecord& race, bool fastest);
    /// @throws std::runtime_error when they can't be written
    void save();

private:
    std::filesystem::path racesFile_;
    std::filesystem::path statsFile_;
    std::vector<RaceRecord> races_;
    DriverStats stats_;
    bool racesChanged_ = false;
    bool statsChanged_ = false;
};

} // namespace lcd
