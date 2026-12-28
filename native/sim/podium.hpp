#pragma once

#include "sim/aerial_tour.hpp"
#include "sim/ground.hpp"
#include "sim/race.hpp"
#include "sim/show_cameras.hpp"
#include "sim/track.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

/// The first three of a race on the podium: their cars side by side on the start's straight for some seconds,
/// and then the podium over the circuit from the air, before the result's page (the web's `podium-shot.ts`).
/// Only a picture: the cars themselves drive on, out of sight.
namespace lcd {

/// One of the first three, by `RaceState::Standing::car`
struct PodiumPlace {
    int position = 0;
    std::size_t car = 0;
    bool player = false;

    bool operator==(const PodiumPlace&) const = default;
};
/// The first three once they are known: each has seen the flag, or nobody's race goes on. Nobody until then.
/// @param results in their order
std::vector<PodiumPlace> podiumPlaces(std::span<const RaceResult> results, bool closed);

/// When what is shown
class PodiumFlow {
public:
    enum class Stage {
        /// No result
        None,
        /// The player's race is over, the first three aren't known yet
        Waits,
        /// The cars
        Shot,
        /// The podium
        Board,
        /// The result's page
        Done
    };
    // So long each lasts at most (s)
    static constexpr double kWaits = 30.0;
    static constexpr double kShot = 6.0;
    static constexpr double kBoard = 30.0;

    /// @param board the podium may follow the cars
    /// @param stand puts these three there, and says whether it could
    void update(std::span<const RaceResult> results, bool closed, double seconds, bool board,
                const std::function<bool(const std::vector<PodiumPlace>&)>& stand);
    /// From the cars to the podium, and from there to the page
    /// @returns whether there was anything to pass over
    bool skip();

    Stage stage() const { return stage_; }
    /// Into the cars' and into the podium's time (s)
    double shotTime() const { return shot_; }
    double boardTime() const { return board_; }

private:
    void toBoard();

    Stage stage_ = Stage::None;
    double waited_ = 0.0;
    double shot_ = 0.0;
    double board_ = 0.0;
    bool boardWanted_ = false;
};

/// How flat the road is where three cars would stand (degrees)
struct PodiumStretch {
    /// Across them, + up to their left
    double bank = 0.0;
    /// The steepest there and ahead of them, any way
    double tilt = 0.0;
};
/// None where they don't fit, the road turns, or it has no ground
std::optional<PodiumStretch> podiumStretch(const Track& track, Ground& ground, double s);
/// Where along the lap they stand: at the pole's place, or if that is banked on a flatter stretch near it
double podiumDistance(const Track& track, Ground& ground, double pole);

/// Where they stand
struct PodiumSet {
    struct Slot {
        /// Of the car's model, on the ground
        Vector3 position;
        Quaternion turn;
    };
    /// The first in the middle, the second on their right, the third on their left
    std::array<Slot, 3> stands;
    // Along the ground under the first
    Vector3 forward;
    Vector3 left;
};
/// None where the road is too narrow
std::optional<PodiumSet> podiumSet(const Track& track, Ground& ground);
/// In front of them, past them from their right to their left
/// @param share of the shot, 0 to 1
/// @param aspect the picture's width over its height
ShowView podiumView(const PodiumSet& set, double share, double aspect);
/// A camera isn't lower than this over the ground
void liftOverGround(Vector3& camera, Ground& ground);

/// All of it, frame by frame
class Podium {
public:
    /// Another circuit, or none; both have to last as long
    void setCircuit(const Track* track, Ground* ground);
    /// @param race none without one
    /// @param board as PodiumFlow's
    void update(const RaceState* race, double seconds, bool board);
    bool skip();

    using Stage = PodiumFlow::Stage;
    Stage stage() const { return flow_.stage(); }
    /// It has the picture, the keys and the buttons
    bool shows() const { return stage() == Stage::Shot || stage() == Stage::Board; }
    bool shot() const { return stage() == Stage::Shot; }
    /// Of the podium's time, 0 to 1
    double boardShare() const { return flow_.boardTime() / PodiumFlow::kBoard; }

    /// Who stands there, the first first, during the shot
    const std::vector<PodiumPlace>& places() const { return places_; }
    /// Where a car stands during the shot; none for one out of sight
    const PodiumSet::Slot* slotOf(std::size_t car) const;
    /// Where the first stands, during the shot
    Vector3 middle() const { return set_ ? set_->stands[0].position : Vector3{}; }
    /// @param haze AerialTour::view's
    /// @returns none while it doesn't show
    std::optional<ShowView> view(double aspect, double haze);

private:
    /// The stage has changed from this one
    void settle(Stage before);

    const Track* track_ = nullptr;
    Ground* ground_ = nullptr;
    PodiumFlow flow_;
    std::vector<PodiumPlace> places_;
    std::optional<PodiumSet> set_;
    /// Made when first needed
    std::optional<AerialTour> tour_;
};

} // namespace lcd
