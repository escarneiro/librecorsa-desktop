#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

/// The career's ladders (the web's `ladder.ts`): what series each discipline has, what they are raced in and
/// where, and which a promotion opens. Cars and circuits are known by their ids, whether they are there or
/// not
namespace lcd::career {

enum class Discipline { Road, Historic, Formula, SportsCar };
inline constexpr std::array<std::string_view, 4> kDisciplineNames{"road", "historic", "formula", "sportsCar"};

/// Of a season, or of a race
enum class Length { Short, Medium, Long, Full };
inline constexpr std::array<std::string_view, 4> kLengthNames{"short", "medium", "long", "full"};

enum class Level { Low, Medium, High, Expert };
inline constexpr std::array<std::string_view, 4> kLevelNames{"low", "medium", "high", "expert"};
inline constexpr std::array kLevels{Level::Low, Level::Medium, Level::High, Level::Expert};

struct Series {
    std::string id;
    /// The name it has in every region
    std::string family;
    Discipline discipline{};
    /// Its column on the ladder; 0 where a career starts
    int tier = 0;
    /// "americas", "europe", "asiaPacific", or none
    std::string region{};
    /// The player picks one, and all race it
    std::vector<std::string> cars{};
    /// The best first: a shorter season races the first ones
    std::vector<std::string> calendar{};
    /// Of a race of full length
    double kilometres = 0.0;
    /// Cars, the player's included
    int grid = 0;
    /// Of the others at the High level
    int skill = 0;
    /// Promoted from this place or better
    int promoteTop = 0;
    /// Stops that a race asks for, by its length
    std::array<int, 4> stops{};
    /// What a promotion opens
    std::vector<std::string> next{};
    /// The top of its ladder
    bool last = false;
    /// It races in the rain too. Decides the weather of rounds in the players' saves: never to change
    bool allWeather = false;
    /// The first career that was released knew it, and may have changed a season in it. Never to change
    /// either
    bool released = false;
};

const std::vector<Series>& allSeries();
/// None for no such id
const Series* seriesOf(std::string_view id);

/// Cars and circuits by their ids
struct Content {
    std::set<std::string, std::less<>> tracks;
    std::set<std::string, std::less<>> cars;
};

/// What a series has of that
struct SeriesContent {
    std::vector<std::string> calendar;
    std::vector<std::string> cars;
};
SeriesContent contentOf(const Series& series, const Content& content);
/// A car and three circuits are there
bool canBeRaced(const Series& series, const Content& content);
/// Where a career begins: the lowest tier of which something can be raced
std::vector<const Series*> startingSeries(Discipline discipline, const Content& content);
/// What a promotion opens. Where none of it can be raced, what follows that
std::vector<const Series*> promotionChoices(const Series& from, const Content& content);

/// Rounds of a season, out of so many circuits
int roundsFor(Length length, int circuits);
/// Laps of a race on a circuit of so many metres
int lapsFor(const Series& series, Length length, double lap);
/// Stops of a race; none where it is too short
int stopsFor(const Series& series, Length length, int laps);
/// The others' skill at a level
int skillFor(int seriesSkill, Level level);
/// For a finishing place, from 1
int pointsFor(int place);

} // namespace lcd::career
