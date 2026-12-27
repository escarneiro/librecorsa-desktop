#pragma once

#include "sim/car_data.hpp"
#include "sim/dice.hpp"
#include "sim/pit_lane.hpp"

#include <cstddef>
#include <optional>
#include <vector>

/// A computer driver's pit stop (the web's `ai-pit.ts`). Its autopilot can't leave the road, so the field takes the car
/// along a path without forces: off the road, down the lane at the limit, into its box, out again and back up to speed.
namespace lcd {

/// The car is taken off the road this far before the lane leaves it, and moves over to that side from so far before
/// that (m)
inline constexpr double kPitTurnBefore = 35.0;
inline constexpr double kPitMoveOver = 400.0;

/// What a driver comes in for
struct StopOrder {
    CompoundSlot compound = CompoundSlot::Soft;
    /// Beside the tyres (s), 0 for none
    double repair = 0.0;
    /// Only for the weather: called off with it, and made instead of the next one that the race asks for
    bool weather = false;
};

class PitRun {
public:
    enum class Phase { In, Service, Out };
    struct Place {
        double x = 0.0, z = 0.0;
        /// atan2(dx, dz) of the way it goes
        double yaw = 0.0;
        /// m/s
        double speed = 0.0;
        /// Along the lane, and right of its middle (m)
        double laneM = 0.0;
        double offset = 0.0;
    };
    struct Step {
        Place place;
        /// The crew has just finished
        bool served = false;
        /// It is back on the road
        bool released = false;
    };

    /// @param lane, dice have to live as long
    /// @param box none where the lane has no boxes: it stops halfway
    /// @param speed m/s, at `x`, `z`
    PitRun(const PitLane& lane, const PitBox* box, double x, double z, double speed, const StopOrder& order, Dice& dice);

    /// @param clear nobody comes up to where the lane rejoins the road. Otherwise it waits, for some seconds
    Step step(double seconds, bool clear);
    Place placeAt(double laneM) const;

    Phase phase() const { return phase_; }
    double laneM() const { return at_; }
    /// Of the crew's work (s)
    double left() const { return left_; }
    double total() const { return total_; }
    StopOrder order;

private:
    double offsetAt(double laneM) const;

    const PitLane* lane_;
    const PitBox* box_;
    Dice* dice_;
    Phase phase_ = Phase::In;
    double at_ = 0.0;
    double speed_ = 0.0;
    double left_ = 0.0;
    double total_ = 0.0;
    double held_ = 0.0;
    double startM_ = 0.0;
    double startOffset_ = 0.0;
    double braking_ = 0.0;
    double limit_ = 0.0;
    double releaseM_ = 0.0;
};

/// A car that comes in on its last lap would take the flag in the lane
bool lanePassesLine(const PitLane& lane);

/// In which laps to make the stops that a race asks for: spread over it, a little otherwise for each driver
std::vector<int> plannedStops(int laps, int stops, Dice& dice);

enum class StopReason { Damage, Tyres };
/// A stop that nobody asked for
/// @param wear of the worst tyre once it is at the way in, 1 where its grip falls away
/// @param damage 0 to 1; none where nothing breaks
std::optional<StopReason> ownStop(double wear, std::optional<double> damage, int lapsLeft);

/// Whose box is whose: the player's in the middle, the others' spread over the rest
/// @param slot 0 for the player
std::size_t boxOf(const PitLane& lane, std::size_t slot, std::size_t cars);

} // namespace lcd
