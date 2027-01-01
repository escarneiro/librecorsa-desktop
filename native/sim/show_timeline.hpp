#pragma once

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

/// The show before a career's round, as a plan of which scene comes when, laid out on its music's own parts
/// so that each lands on its beat (the web's `show-timeline.ts`). It waits at its last scene, the start's
/// card: nothing begins by itself.
namespace lcd {

enum class ShowKind {
    /// A round straight from its grid: the title, the circuit, the flight over it, the tyres, the grid, the
    /// card
    Race,
    /// With a qualifying: the same, and in the grid's place who takes part
    Qualifying,
    /// The race after that: its grid alone
    Grid,
    /// A test day: a shorter opening, and the car
    Test
};

enum class ShowSceneId { Title, Circuit, Aerial, Tyres, GridIntro, GridPair, Field, Car, Ready };

/// Where the music's parts begin (s): the tyres', the grid's, and its peak, at which pole is shown
struct ShowMarks {
    double tyres = 43.0;
    double grid = 52.0;
    double climax = 88.0;
};

struct ShowScene {
    ShowSceneId id = ShowSceneId::Ready;
    /// On the show's clock (s); the last never ends
    double start = 0.0;
    double end = 0.0;
    /// Of the grid's pairs, from the back
    std::optional<int> pair{};
};

struct ShowTimeline {
    // How long some of them last (s)
    static constexpr double kTitle = 4.5;
    static constexpr double kCircuit = 9.0;
    static constexpr double kGridIntro = 3.5;
    static constexpr double kShortestPair = 2.2;
    static constexpr double kLongestPair = 3.6;

    ShowKind kind = ShowKind::Race;
    std::vector<ShowScene> scenes;
    /// The start's card
    double ready = 0.0;
    /// Where the music starts (s)
    double musicFrom = 0.0;
    /// 0 without a grid
    double pairLength = 0.0;
};
/// @param cars on the grid, or in the qualifying
ShowTimeline showTimeline(ShowKind kind, int cars, const ShowMarks& marks = {});

struct ShowMoment {
    ShowScene scene;
    std::size_t index = 0;
    /// Into the scene (s), and of it (0 to 1; 0 for the last)
    double local = 0.0;
    double progress = 0.0;
};
ShowMoment sceneAt(const ShowTimeline& timeline, double time);

/// Who stands beside whom, by their places from 0, from the back: with an odd one, the last stands alone
std::vector<std::vector<std::size_t>> gridPairs(std::size_t cars);

/// The flight's shots share its scene
struct AerialCut {
    int shot = 0;
    double local = 0.0;
    double length = 0.0;
};
AerialCut aerialCut(double scene, double local);

/// Where a press goes to from here: the next scene, but of the grid's pairs only the player's and pole
double nextStop(const ShowTimeline& timeline, double time, std::optional<int> playerPair = std::nullopt);

/// Where the show is, from frame to frame
class ShowClock {
public:
    explicit ShowClock(ShowTimeline timeline) : timeline_(std::move(timeline)) {}

    const ShowTimeline& timeline() const { return timeline_; }
    double time() const { return time_; }
    ShowMoment at() const { return sceneAt(timeline_, time_); }
    bool onCard() const { return time_ >= timeline_.ready; }

    // Each returns whether another scene came
    bool step(double seconds);
    bool next(std::optional<int> playerPair = std::nullopt);
    /// To the start's card
    bool skip();

private:
    bool settle();

    ShowTimeline timeline_;
    double time_ = 0.0;
    std::optional<std::size_t> scene_;
};

} // namespace lcd
