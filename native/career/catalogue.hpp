#pragma once

#include "career/career.hpp"
#include "career/ladder.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {
struct GameContent;
}

namespace lcd::career {

// The career's own cars and circuits: what is known of them without their files, and which of them can be
// driven here.

struct CircuitFacts {
    std::string id;
    std::string name;
    std::string layout;
    std::string country;
    std::string city;
    /// Metres
    double length = 0.0;
    int turns = 0;
    /// Raced under lights
    bool night = false;
    struct Outline {
        double width = 0.0;
        double height = 0.0;
        /// As an SVG path
        std::string path;
    };
    std::optional<Outline> outline;
};

struct CarFacts {
    std::string id;
    std::string title;
    int year = 0;
    /// "road", "gt3"...
    std::string classId;
};

const std::vector<CircuitFacts>& allCircuits();
const std::vector<CarFacts>& allCars();
/// None for an id that no series has
const CircuitFacts* circuitFacts(std::string_view id);
const CarFacts* carFacts(std::string_view id);

/// All that the ladders name, there or not: careers are laid out over it
const Content& wholeContent();
/// Metres; 0 for an unknown one
double lapLengthOf(const std::string& circuit);

/// The game's id of a career's car or circuit as a package names it, one that ships with the game or the
/// content server has (`mod:<package>/<id>`); none for one that no package is
std::optional<std::string> contentIdOf(bool car, std::string_view id);

/// Which of the career's cars and circuits are here, and as what. The one place that knows: once they can be
/// downloaded, what was downloaded is listed in the game's content under the career's own ids
class Installed {
public:
    Installed() = default;
    explicit Installed(const GameContent& content);

    /// Others in their places, for trials: `{"cars": {"liana": "mod:..."}, "circuits": {"chang":
    /// "test_pad"}}`
    /// @return what can't be used of it, "" for nothing
    std::string standIn(std::string_view text, const GameContent& content);

    /// The game's id of a career's car or circuit; none when it isn't here or can't be driven
    std::optional<std::string> car(const std::string& id) const { return find(cars_, id); }
    std::optional<std::string> circuit(const std::string& id) const { return find(circuits_, id); }

private:
    using Names = std::map<std::string, std::string>;
    static std::optional<std::string> find(const Names& names, const std::string& id);
    Names cars_;
    Names circuits_;
};

/// Why a round can't be driven here
struct Missing {
    /// Ids, "" for one that is here
    std::string car;
    std::string circuit;
    bool operator==(const Missing&) const = default;
};
/// Of the next round, or before the season its test day; none when it can be driven, or there is none
std::optional<Missing> missingFor(const Career& career, const Installed& installed);

} // namespace lcd::career
