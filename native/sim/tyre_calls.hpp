#pragma once

#include "sim/car_data.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>

/// Which tyres the computer's drivers want as the weather changes, in a race with a pit lane, and whose turn it is to
/// come in for them (the web's `ai-weather-tyres.ts`). They go by the water on the racing line, as the player's own
/// automatic choice does, but come off rain tyres later than they went on them: a line about to be dry sends nobody in
/// and out. Each driver judges it a little otherwise. They are told in the order of the race, one after another, and
/// go in one at a time.
namespace lcd {

enum class TyreKind { Slick, Intermediate, Wet };
TyreKind kindOf(CompoundSlot tyres);

/// Water on the line (mm)
struct TyreThresholds {
    double interOn = 0.0;
    double interOff = 0.0;
    double wetOn = 0.0;
    double wetOff = 0.0;

    /// @param nerve from -1, careful, to 1: stays on slicks for longer, and is back on them sooner
    static TyreThresholds of(double nerve);
};

/// What the water calls for
/// @param from what the driver has settled on so far
TyreKind kindFor(double lineWater, TyreKind from, const TyreThresholds& by);

class TyreCalls {
public:
    /// A new race
    void reset(std::uint32_t seed);

    struct Car {
        std::string_view code;
        CompoundSlot tyres = CompoundSlot::Soft;
        /// In the race, 0 for the leader
        std::size_t rank = 0;
        int lapsDone = 0;
        /// With the one it is on
        int lapsLeft = 0;
        /// On the road, and not out or finished
        bool racing = true;
    };
    struct Call {
        /// What it has settled on: on a dry road its own slicks
        CompoundSlot tyres = CompoundSlot::Soft;
        /// Not what it has on
        bool change = false;
        /// It is to come in for them now
        bool due = false;
    };
    /// @param now of the race (s)
    Call update(double now, double lineWater, const Car& car);
    /// For any stop: what it has settled on, if that isn't what it has on
    std::optional<CompoundSlot> forStop(std::string_view code, CompoundSlot tyres) const;
    /// It has stopped, and goes on with these
    void stopped(std::string_view code, double now, int lapsDone, CompoundSlot tyres);

    /// Whether a car may turn into the lane, or the last one in is too near
    /// @param lastChance it can't stop any more after this lap
    bool mayEnter(std::string_view code, double now, bool lastChance) const;
    /// It might not. The next time round it may, but for right beside another
    void turnedAway(std::string_view code, double now);
    void entered(std::string_view code, double now);
    /// Back at an earlier moment: what came after it never was
    void goBack(double now);

private:
    static constexpr double kNever = -std::numeric_limits<double>::infinity();
    struct Driver {
        TyreThresholds by;
        double jitter = 0.0;
        /// Settled on, once it was asked
        std::optional<TyreKind> kind{};
        double since = 0.0;
        CompoundSlot slick = CompoundSlot::Medium;
        double stopAt = kNever;
        double stopLaps = kNever;
    };
    Driver& driver(std::string_view code, CompoundSlot tyres);

    std::map<std::string, Driver, std::less<>> drivers_;
    std::map<std::string, double, std::less<>> waiting_;
    std::uint32_t seed_ = 0;
    double lastEntry_ = kNever;
};

} // namespace lcd
