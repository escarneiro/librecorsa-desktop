#pragma once

#include "career/career.hpp"
#include "career/career_score.hpp"

#include <optional>
#include <string>
#include <variant>
#include <vector>

/// What the career's screens show, worked out from a career (the web's `career-view.ts`), before it is put
/// into words
namespace lcd::career {

using SeriesList = std::vector<const Series*>;

/// A discipline for the one who chooses it
struct Outline {
    SeriesList starts;
    /// The last series that can be raced
    SeriesList top;
    /// Championships from the start to the top
    int steps = 0;
};
/// None when nothing of it can be raced
std::optional<Outline> outlineOf(Discipline discipline, const Content& content);

/// Around the series a career is in
struct Path {
    /// Left behind by a promotion
    SeriesList done;
    SeriesList next;
    /// Empty where `next` leads there
    SeriesList top;
    /// Tiers between those two
    int between = 0;
};
Path pathOf(const Career& career, const Series& current, const Content& content);

struct Promotion {
    enum class State { NotStarted, OnPace, Behind };

    /// None before the first round
    std::optional<int> place{};
    int places = 0;
    State state = State::NotStarted;
    /// Points ahead of the first who isn't promoted, or behind the last who is
    std::optional<int> gap{};
    int rounds = 0;
    int raced = 0;

    bool operator==(const Promotion&) const = default;
};
Promotion promotionOf(const Season& season);

/// The player's season in figures; none where no round has them
struct SeasonFigures {
    int raced = 0;
    std::optional<double> start{};
    std::optional<double> finish{};
    int outs = 0;
    std::optional<int> incidents{};
    /// Rounds that counted incidents
    int counted = 0;
    int lapsLed = 0;
    /// And of how many
    std::optional<std::pair<int, int>> cleanLaps{};

    bool operator==(const SeasonFigures&) const = default;
};
SeasonFigures figuresOf(const Season& season);

/// A raced round's score, with the parts of its multiplier that can still be told
struct ScoreView {
    RaceScore score{};
    /// They add up to the multiplier the round was given
    bool known = false;
    /// Which of `RaceScore::parts` to show
    std::array<bool, 5> shown{};
};
ScoreView scoreViewOf(const RoundResult& round, bool second, const RaceSettings& race, int seriesSkill);
/// Whom the round was raced against: a skill or a level; none when it can't be told
std::variant<std::monostate, int, Level> rivalsOf(const RoundResult& round, const ScoreView& view);

/// What a race would be multiplied by
struct MultiplierView {
    double base = 0.0;
    /// What driving can still add
    double upTo = 0.0;
};
MultiplierView multiplierOf(const Season& season);

/// The next round as it will be raced
struct Briefing {
    int round = 0;
    int rounds = 0;
    std::string track;
    int laps = 0;
    int stops = 0;
    Conditions conditions{};
    double skill = 0.0;
};
/// None before the season starts, or once it is over
std::optional<Briefing> briefingOf(const Career& career);

/// The next round's conditions, or any other's of the season
Conditions conditionsOf(const Career& career, const Season& season, int round);

/// If it ended now
SeasonScore scoreSoFar(const Season& season);
SeasonEnd::Outcome outcomeOf(const SeasonRecord& record);

struct Place {
    std::string track;
    std::string car;

    bool operator==(const Place&) const = default;
};
/// Where to go on racing after a season: its car, on its last circuit
/// @param record none for the career's last
std::optional<Place> lastPlaceOf(const Career& career, const SeasonRecord* record = nullptr);

struct Progress {
    enum class Phase { BeforeSeason, Racing, SeasonDone, Choosing, Finished };

    /// From 1
    int season = 0;
    Phase phase{};
    int raced = 0;
    int rounds = 0;
    /// The last one it was in; none for one unknown here
    const Series* series = nullptr;
};
Progress progressOf(const Career& career);

/// A finished season as it was; none where only its result is kept
std::optional<Season> seasonOf(const SeasonRecord& record);
/// The one that a round of a series was raced in last, the season under way first
std::optional<Season> seasonRaced(const Career& career, std::string_view series);
/// As it stood after a round; -1 for before the first
Season seasonUntil(const Season& season, int round);

} // namespace lcd::career
