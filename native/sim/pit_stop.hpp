#pragma once

#include "sim/driven_car.hpp"
#include "sim/pit_lane.hpp"
#include "sim/race_stops.hpp"
#include "sim/setup_data.hpp"

#include <cstddef>
#include <functional>
#include <optional>

/// The player's pit stops (the web's `pit-stop.ts`): the limiter, the box and its crew. What a speeding call or a missed
/// stop costs is the race's to say.
namespace lcd {

enum class PitPhase {
    Track,
    /// Called in, and near the way in
    Approach,
    Lane,
    /// In the box, not standing yet
    Box,
    Servicing,
    /// The green light out
    Released
};

/// What the crew is to do
struct PitOrders {
    CompoundSlot compound = CompoundSlot::Soft;
    bool repair = true;
    /// Called in
    bool boxing = false;

    bool operator==(const PitOrders&) const = default;
};

/// How a stop stands, for the instruments
struct PitReading {
    PitPhase phase = PitPhase::Track;
    bool limiter = false;
    double limitKmh = 0.0;
    /// Faster than the limit, wherever it is
    bool overLimit = false;
    int speedingCalls = 0;
    /// Along the lane to the box (m, negative past it), while a stop there may still come
    std::optional<double> toBox;
    /// Whole metres to where the lane leaves the road, on the way in
    std::optional<double> toEntry;
    bool entryOnRight = false;
    std::size_t box = 0;
    /// Of the crew's work (s)
    double left = 0.0;
    double total = 0.0;
    /// What the repair takes, or would (s)
    double repair = 0.0;
    /// 0 to 1
    double damage = 0.0;
    PitOrders orders;
    int stops = 0;
    /// Asked for by the race
    int required = 0;
    /// It asks for two different compounds, too: whether they were used
    std::optional<bool> twoCompounds;

    bool operator==(const PitReading&) const = default;
};

/// How long the crew takes to change the tyres (s): most stops are clean, some have a sticky wheel nut
/// @param chance from 0 to below 1, new each time
double tyreChangeSeconds(const std::function<double()>& chance);
/// And to repair (s): nothing for a scratch
double repairSeconds(double damage, int punctures);
/// Which box is the player's: the middle one, as long as nobody races
std::size_t playersBox(const PitLane& lane);
/// Whether the painted box shows: once called in or in the lane, and while the crew would have something to repair
bool pitBoxShown(const PitReading& pit);
/// Whether the way into it does: called in, and not stopped yet
bool pitGuideShown(const PitReading& pit);

class PitStops {
public:
    struct Frame {
        double seconds = 0.0;
        std::optional<PitSpot> spot;
        /// Lap position (m)
        double s = 0.0;
        /// m/s, either way
        double speed = 0.0;
        double damage = 0.0;
        int punctures = 0;
    };
    struct Step {
        PitReading reading;
        /// Called for speeding just now, once a visit
        bool speeding = false;
        /// The crew has just finished: what to fit, and whether to repair
        std::optional<PitOrders> served;
    };

    /// @param lane has to live as long; none on a circuit without one, where only the limiter works
    PitStops(const PitLane* lane, CompoundSlot compound, std::function<double()> chance);

    Step update(const Frame& f);
    /// What the limiter and the crew leave of the driver's controls
    /// @param speed m/s, either way
    void hold(PlayerInput& input, double speed) const;

    const PitOrders& orders() const { return orders_; }
    void order(const PitOrders& orders) { orders_ = orders; }
    /// By the driver's key. Where the speed limit holds it is on by itself
    void toggleLimiter();
    bool limiterOn() const { return zoneLimiter_ || ownLimiter_; }
    /// Before a rolling start's green flag the limiter knows its speed, where that is slower
    struct Formation {
        double pace = 0.0;
        /// It is on without the driver's key
        bool assisted = false;
    };
    std::optional<Formation> formation;
    /// At the green flag, where the driver's key had it on
    void releaseLimiter() { ownLimiter_ = false; }
    /// What it holds the car to (m/s), if it is on
    std::optional<double> limiter() const;
    /// The crew or a tow holds the car
    bool holdsCar() const { return phase_ == PitPhase::Servicing || tow_.has_value(); }

    /// Under tow, each frame of it: held wherever it stands, and shown as the crew at work once in the lane
    void towing(double left, double total);
    /// Let go as after a stop, though it was none
    void endTow();

    /// The car is back at an earlier moment: no stop goes on, and no tow. Those that were made stay made
    void goBack();

    /// A new run: stops, calls and limiter start again. Of the orders only whether to repair stays
    /// @param compound on the car now
    void reset(CompoundSlot compound);

    /// What a race asks for, before each `update` in one
    struct Asked {
        int required = 0;
        bool twoCompounds = false;
        std::size_t box = 0;
        /// It drives on these now
        CompoundSlot tyres = CompoundSlot::Soft;
    };
    void inRace(const std::optional<Asked>& asked);
    int made() const { return stops_; }
    const CompoundsUsed& used() const { return used_; }

    const PitLane* lane() const { return lane_; }
    /// None without a lane
    const PitBox* box() const;

private:
    PitReading reading(const Frame& f, bool inLane) const;

    struct Tow {
        double left = 0.0;
        double total = 0.0;
    };

    const PitLane* lane_;
    std::function<double()> chance_;
    PitOrders orders_;
    std::size_t box_ = 0;
    PitPhase phase_ = PitPhase::Track;
    bool ownLimiter_ = false;
    bool zoneLimiter_ = false;
    double overSeconds_ = 0.0;
    bool calledThisVisit_ = false;
    bool servedThisVisit_ = false;
    bool wasInLane_ = false;
    double releaseLeft_ = 0.0;
    double left_ = 0.0;
    double total_ = 0.0;
    double repair_ = 0.0;
    int calls_ = 0;
    int stops_ = 0;
    std::optional<Asked> asked_;
    CompoundsUsed used_;
    std::optional<Tow> tow_;
};

} // namespace lcd
