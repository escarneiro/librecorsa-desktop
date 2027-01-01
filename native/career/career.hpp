#pragma once

#include "career/career_pace.hpp"
#include "career/ladder.hpp"
#include "career/rivals.hpp"
#include "sim/car_damage.hpp"
#include "sim/weather.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// A player's career (the web's `career-state.ts`): up one discipline's ladder, a season at a time. Finishing
/// a season in the places that are promoted opens the next series; a season missed is raced again, three
/// times at most.
///
/// Functions that change a career say whether they did, and note the time then: ms since 1970, as `now`.
/// The `other` members hold what a save has that this version doesn't know, as JSON, to be written back.
namespace lcd::career {

inline constexpr int kMostAttempts = 3;
inline constexpr int kMostMulligans = 6;

inline constexpr std::array<std::string_view, 8> kObjectiveNames{
    "poleThreat", "qualifyPro",    "podiumThreat", "consistent",
    "cleanRacer", "leadTheCharge", "putInTheWork", "fastestLap"};
struct Objective {
    enum class Kind {
        PoleThreat,
        QualifyPro,
        PodiumThreat,
        Consistent,
        CleanRacer,
        LeadTheCharge,
        PutInTheWork,
        FastestLap
    };

    Kind kind{};
    /// A place, a mean one, or a count, by kind
    double target = 0.0;

    bool operator==(const Objective&) const = default;
};

struct RaceSettings {
    Length length = Length::Short;
    /// While the others follow the player's pace, the level under their skill: what older versions read
    Level level = Level::Expert;
    DamageLevel damage = DamageLevel::Reduced;
    /// Cars, the player's included
    int grid = 8;
    /// Minutes, 0 for none
    int qualifying = 5;
    /// The others follow the player's pace
    bool following = false;
    std::string other{};

    bool operator==(const RaceSettings&) const = default;
};

struct SeasonSettings {
    Length length = Length::Medium;
    /// In the order they are raced
    std::vector<std::string> circuits{};
    int mulligans = 3;
    std::string car{};
    std::string other{};

    bool operator==(const SeasonSettings&) const = default;
};

/// The player among the rivals' ids
inline constexpr std::string_view kMe = "me";

struct RoundLine {
    std::string who;
    int place = 0;
    int points = 0;
    bool out = false;

    bool operator==(const RoundLine&) const = default;
};

/// What multiplies a race's score, in the order of `MultiplierPart`
enum class MultiplierPart { Rivals, Length, Damage, Incidents, Realism };
using MultiplierParts = std::array<double, 5>;
inline constexpr std::array<std::string_view, 5> kMultiplierNames{"ai", "length", "damage", "incidents",
                                                                  "realism"};

struct RoundResult {
    std::string track;
    int laps = 0;
    int place = 0;
    int grid = 0;
    int points = 0;
    int lapsDone = 0;
    int lapsLed = 0;
    bool fastestLap = false;
    /// s
    double penalty = 0.0;
    bool out = false;
    double score = 0.0;
    double multiplier = 0.0;
    std::vector<RoundLine> lines{};

    // Only in seasons of the second scoring
    std::optional<int> cleanLaps{};
    /// The mean place at the ends of the laps
    std::optional<double> meanPlace{};
    std::optional<int> incidents{};
    /// The lowest in force, by its place in `kRealismOrder`
    std::optional<int> realism{};
    /// Mulligans spent before the one that counted
    std::optional<int> retries{};
    /// The others' skill, while they follow the player's pace
    std::optional<double> skill{};
    /// What the score was multiplied by, as the settings may change afterwards
    std::optional<MultiplierParts> parts{};
    std::string other{};

    bool operator==(const RoundResult&) const = default;
};

/// A season's test days on one circuit in one car
struct TestDay {
    std::string track;
    std::string car;
    int laps = 0;
    /// Of the player's own clean laps (ms)
    std::optional<double> best{};
    std::optional<double> aim{};
    std::optional<int> cleanLaps{};
    std::string other{};

    bool operator==(const TestDay&) const = default;
};

struct Season {
    std::string series;
    int attempt = 1;
    /// Its settings are fixed
    bool started = false;
    SeasonSettings settings{};
    RaceSettings race{};
    /// The rivals, by id
    std::vector<std::string> grid{};
    /// One for each circuit, empty until it is raced
    std::vector<std::optional<RoundResult>> rounds{};
    int mulligansUsed = 0;
    std::vector<Objective> objectives{};
    /// Rivals that came along from the season before
    std::vector<std::string> carried{};
    /// The round under way, kept so that one that was left isn't free
    std::optional<int> racing{};
    std::vector<TestDay> tests{};
    /// Scored in the second way (`career_score.hpp`), which a season keeps from its start to its end
    bool secondScoring = false;
    std::optional<double> followingSkill{};
    /// Mulligans spent on a round, and which one
    std::optional<int> retries{};
    std::optional<int> retriesFor{};
    std::string other{};

    /// Raced next; none when all are, or before the start
    std::optional<int> nextRound() const;
    /// The last one with a result, if all before it have one and none after
    std::optional<int> latestRound() const;

    bool operator==(const Season&) const = default;
};

struct Standing {
    std::string who;
    int points = 0;
    int wins = 0;
    int podiums = 0;
    /// Rounds raced
    int starts = 0;
    int best = 99;

    bool operator==(const Standing&) const = default;
};

/// What a season's score is made of
struct SeasonScore {
    double races = 0.0;
    double championship = 0.0;
    double points = 0.0;
    double objectives = 0.0;
    double firstClear = 0.0;
    double mulligans = 0.0;
    double multiplier = 0.0;
    double score = 0.0;

    bool operator==(const SeasonScore&) const = default;
};

struct SeasonRecord {
    struct Archive {
        struct Aim {
            Objective objective{};
            bool done = false;

            bool operator==(const Aim&) const = default;
        };
        std::vector<std::string> circuits{};
        std::vector<std::optional<RoundResult>> rounds{};
        std::vector<Standing> standings{};
        std::vector<Aim> objectives{};
        SeasonScore parts{};
        /// Promoted with the player
        std::vector<std::string> alongside{};
        RaceSettings race{};

        bool operator==(const Archive&) const = default;
    };

    std::string series;
    int attempt = 1;
    std::string car;
    int place = 0;
    int points = 0;
    bool promoted = false;
    bool secondScoring = false;
    int objectivesDone = 0;
    int objectivesTotal = 0;
    int mulligansUsed = 0;
    int rounds = 0;
    int wins = 0;
    int podiums = 0;
    double score = 0.0;
    double endedAt = 0.0;
    std::optional<Archive> archive{};
    std::string other{};

    bool operator==(const SeasonRecord&) const = default;
};

struct Career {
    enum class Status { Active, Complete, Over };

    std::string id;
    Discipline discipline{};
    Status status = Status::Active;
    std::int64_t seed = 0;
    double startedAt = 0.0;
    double updatedAt = 0.0;
    std::vector<Rival> rivals{};
    std::vector<SeasonRecord> history{};
    /// None between a promotion and the choice of what comes next, and at the end
    std::optional<Season> season{};
    /// Series that may be chosen
    std::vector<std::string> choices{};
    double score = 0.0;
    /// Rivals met so far: a new grid takes new ones first
    std::vector<std::string> met{};
    /// Its settings go on, and who was promoted
    std::optional<Season> lastSeason{};
    std::string other{};

    const Rival* rival(std::string_view rivalId) const;

    bool operator==(const Career&) const = default;
};

// ---- A season

/// After the rounds raced: by points, wins, podiums, then the best finish
std::vector<Standing> standingsOf(const Season& season);
int placeOf(std::span<const Standing> standings, std::string_view who);
/// How many are promoted from a grid of so many
int promotionPlaces(const Series& series, int grid);
/// The skill the others race at
double fieldSkill(int seriesSkill, const RaceSettings& race, std::optional<double> following);
SeasonScore seasonScore(const Season& season, bool promoted);
/// Fewer allowed is worth more
double mulliganBonus(int allowed);

/// None when the series isn't one to start in. The others follow the player's pace until a level is chosen
std::optional<Career> newCareer(Discipline discipline, std::string_view series, const Content& content,
                                std::int64_t seed, double now);
/// Before its first race; none when the series can't be raced
/// @param before the one whose settings go on
std::optional<Season> newSeason(const Career& career, std::string_view series, const Content& content,
                                int attempt, const Season* before);
/// Among the choices, until the season starts
bool chooseSeries(Career& career, std::string_view series, const Content& content, double now);

struct SeasonChange {
    std::optional<Length> length{};
    std::optional<std::vector<std::string>> circuits{};
    std::optional<int> mulligans{};
    std::optional<std::string> car{};
};
/// Before the season starts
bool changeSeason(Career& career, const SeasonChange& change, const Content& content, double now);

/// A level alone also ends following the player's pace
struct RaceChange {
    std::optional<Length> length{};
    std::optional<Level> level{};
    std::optional<DamageLevel> damage{};
    std::optional<int> grid{};
    std::optional<int> qualifying{};
    std::optional<bool> following{};
};
/// Between any rounds, but for the grid's size
bool changeRace(Career& career, const RaceChange& change, double now);

/// A circuit's lap in metres, 0 where it isn't known
using LapLength = std::function<double(const std::string&)>;
bool startSeason(Career& career, const LapLength& lapLength, double now);

/// What an older version left half set about following the player's pace, put right
void settle(Career& career);

struct Conditions {
    WeatherKind weather{};
    /// By the web's names of the times
    std::string_view time;

    bool operator==(const Conditions&) const = default;
};
/// The same each time the round is raced
/// @param night the circuit is raced under lights
Conditions roundConditions(const Career& career, std::string_view series, int round, bool night);

// ---- Test days

struct TestPlace {
    std::string track;
    int round = 0;
};
/// The next round's circuit
std::optional<TestPlace> testPlace(const Season& season);
const TestDay* testOf(const Season& season, std::string_view track, std::string_view car);
bool addTestDay(Career& career, const TestDay& day, double now);

struct TestAim {
    /// ms
    double lap = 0.0;
    double skill = 0.0;
};
/// The lap to beat: the qualifying lap of the last one that is promoted
/// @param usual a reference lap (ms), `base` its part of one at full pace
std::optional<TestAim> testAim(const Career& career, double usual, double base);
/// The others' skill from the test day before the first round
bool followTest(Career& career, std::string_view track, std::string_view car, const TestAim& aim, double base,
                double now);

struct Calibration {
    bool following = false;
    double skill = 0.0;
    Level level{};
    Known known{};
};
std::optional<Calibration> calibrationOf(const Season& season);

// ---- A round

struct RacePlan {
    struct Driver {
        std::string id;
        /// Under which it races
        std::string code;

        bool operator==(const Driver&) const = default;
    };
    int round = 0;
    std::string track;
    int laps = 0;
    int stops = 0;
    double skill = 0.0;
    bool following = false;
    DamageLevel damage{};
    int qualifying = 0;
    std::string car;
    std::vector<Driver> drivers{};
};
std::optional<RacePlan> racePlan(const Career& career, const LapLength& lapLength,
                                 const std::string& playerCode);

struct RaceOutcome {
    struct Line {
        std::string code;
        bool player = false;
        int place = 0;
        /// Didn't reach the flag, or was disqualified
        bool out = false;
        std::optional<int> grid{};
        std::optional<int> laps{};
        /// ms
        std::optional<double> best{};
        double penalty = 0.0;
    };
    /// As they finished
    std::vector<Line> lines{};
    int laps = 0;
    int lapsLed = 0;
    std::optional<int> cleanLaps{};
    std::optional<double> meanPlace{};
    std::optional<int> incidents{};
    std::optional<int> realism{};
};
/// The next round's result
bool recordRound(Career& career, const RacePlan& plan, const RaceOutcome& outcome, double now);
/// The others' skill after it
bool followRace(Career& career, const RacePlan& plan, const RacePace& pace, double now);
/// Given up: the player is last, without points
bool retireFromRound(Career& career, const RacePlan& plan, double now);
/// Kept until the round has a result
bool markStarted(Career& career, int round, double now);
/// The round is raced again. Not without one left
bool spendMulligan(Career& career, double now);
/// The latest result is thrown away for a mulligan, only in the second scoring. The time is then later than
/// `after`
bool retryRound(Career& career, double after, double now);

// ---- Its end

struct SeasonEnd {
    enum class Outcome { Promoted, Complete, Retry, Over };

    SeasonRecord record;
    Outcome outcome{};
};
/// Once all rounds are raced
std::optional<SeasonEnd> endSeason(Career& career, const Content& content, double now);

} // namespace lcd::career
