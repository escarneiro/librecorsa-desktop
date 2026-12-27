#pragma once

#include "core/vector3.hpp"
#include "sim/track.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

/// What the marshals' posts show (the web's `flag-panels.ts`, by the rule of its `mp-flags.ts`), seen from the cars
/// themselves: race control's own flags (`flags.hpp`) don't depend on it
namespace lcd {

enum class PostFlag {
    None,
    /// For a while after a yellow
    Green,
    Yellow,
    // These two flash
    DoubleYellow,
    Blue
};

class PostFlags {
public:
    PostFlags() = default;
    /// @param posts metres along the lap
    explicit PostFlags(std::vector<double> posts) : posts_(std::move(posts)), states_(posts_.size()) {}

    struct Car {
        std::size_t id = 0;
        Vector3 place;
        Vector3 velocity;
        /// About where it is along the lap (m)
        double s = 0.0;
        /// It has not finished
        bool racing = true;
    };
    /// Or none: then nobody races
    struct Race {
        /// Since the lights went out, until the player has finished
        bool racing = false;
        /// Before it goes in again
        bool safetyCar = false;
        /// The player is shown the blue flag
        bool blue = false;
        /// The player's (m)
        double s = 0.0;
        std::span<const Car> cars;
    };
    /// @param seconds since the last time
    /// @param now any clock's (s)
    void update(double seconds, double now, const Race& race, const Track& track);
    /// To look at: this one near the player, whatever happens
    void showAlways(std::optional<PostFlag> flag) { always_ = flag; }

    PostFlag at(std::size_t post) const { return states_[post].shows; }
    std::size_t count() const { return posts_.size(); }
    /// A flashing one is dark
    static bool between(double now);

private:
    struct State {
        PostFlag shows = PostFlag::None;
        bool yellow = false;
        double greenUntil = 0.0;
    };
    struct Trouble {
        double lasts = 0.0;
        double gone = 0.0;
        bool on = false;
        bool grave = false;
        double s = 0.0;
    };
    void judge(double seconds, double now, const Race& race, const Track& track);

    std::vector<double> posts_;
    std::vector<State> states_;
    std::map<std::size_t, Trouble> cars_;
    /// Since it was last judged, and for how long the race goes on (s)
    double waited_ = 0.0;
    double racingFor_ = 0.0;
    std::optional<PostFlag> always_;
};

} // namespace lcd
