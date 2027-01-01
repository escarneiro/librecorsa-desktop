#pragma once

#include "sim/car_data.hpp"
#include "sim/driver_tuning.hpp"
#include "sim/flags.hpp"
#include "sim/own_pace.hpp"
#include "sim/racecraft.hpp"
#include "sim/track.hpp"

#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

/// What a driver does about the cars around (the web's `planTraffic` and `pathCheck` in `ai-opponents.ts`):
/// follows the car ahead and stays in its tow until there is room and time to pass, leaves a car's width to
/// those alongside, gives up a corner that is another's, covers the inside once, lets those through who are a
/// lap ahead, and goes round cars that stand in the way. It knows only what `RoadCar` says.
///
/// Under a yellow flag or behind the virtual safety car it keeps its place and is slower.
///
/// The web's lanes for two cars side by side through a corner are off there too, and left out.
namespace lcd {

/// A car on the road as the others see it
struct RoadCar {
    /// Otherwise the marshals have taken it away
    bool there = false;
    /// Drives as it likes, and gets more room
    bool player = false;
    // Metres along the lap, and right of the road's middle
    double s = 0.0;
    double lateral = 0.0;
    // m/s, forwards and to the right across the road, and m/s² forwards
    double speed = 0.0;
    double across = 0.0;
    double gaining = 0.0;
    /// Where it points in the world, and against the road (rad)
    double heading = 0.0;
    double askew = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    bool inPits = false;
    RacingLine line = RacingLine::Gt3;
    /// What it should do round the lap. Has to live as long
    const OwnPace* own = nullptr;

    // Of its race: metres since the line at the start, and since where it started from
    double distance = 0.0;
    double driven = 0.0;
    int laps = 0;
    /// Where it started from, 0 for the front
    std::size_t grid = 0;
    /// Share of the car's limits that it drives at
    double pace = 1.0;
    bool retired = false;
    /// It has taken the flag
    bool finished = false;
    /// Its driver has lost it: it spins, stands, or is just coming back
    bool lost = false;
    /// Share of its grip that damage has left it
    double grip = 1.0;
    /// Of a hybrid's battery, 0 to 1
    double charge = 1.0;
    /// The player passed it under a flag, and owes it its place
    bool owed = false;
    /// Its driver isn't busy with anything but racing
    bool racing = true;

    // Metres right of its line, where it is on its way to, and how fast (m/s)
    double aside = 0.0;
    double goal = 0.0;
    double rate = 0.0;
};

/// The one who plans
struct RoadDriver {
    double skill = 0.0;
    /// -1 to 1
    double aggression = 0.0;
    /// Added to everybody's, and times how hard it covers: by its skill (`SkillLevel`)
    double caution = 0.0;
    /// After a mistake that race control called
    double careful = 0.0;
    double covering = 1.0;
    RacingManner manner;
    /// Share of its dry pace in this weather
    double inWeather = 1.0;
    // All that its brakes give on a dry road, and what the air behind others takes from them (m/s²)
    double braking = 12.0;
    double lostToTow = 0.0;
    /// The autopilot in the player's car: it keeps a wide berth, and neither passes nor covers
    bool forPlayer = false;
};

/// Where to go, and how fast
struct Course {
    /// Its line, and as far as it may go from the road's middle (m)
    double line = 0.0;
    double half = 0.0;
    /// To be so far right of its line, moving there at `rate` (m/s)
    double goal = 0.0;
    double rate = 0.0;
    /// As far from its line as the corners let it at full speed (m)
    double reach = 0.0;
    double cap = std::numeric_limits<double>::infinity();
    // Times the pace: to make a pass stick, on the way round a car in a corner, and for one a lap ahead
    double push = 1.0;
    double cutBack = 1.0;
    double yields = 1.0;
    /// And under a flag
    double lift = 1.0;

    BatteryUse battery = BatteryUse::Even;

    /// For a driver's errors: none in the first lap, or while it has lost the car anyway
    bool mayErr = false;
    /// Its steadiness is the driver's own
    UnderPressure nerves;
    /// Nobody is near enough to be hit by an error
    bool alone = false;
};

class TrafficPlan {
public:
    /// @param track has to live as long
    explicit TrafficPlan(const Track& track) : track_(track) {}

    /// What everybody is taken for from now on
    void setClass(const RaceClass& to) { class_ = &to; }

    /// Everybody is where they start from
    /// @param launched they are on their way already
    void start(std::size_t cars, bool launched);
    /// Off the start, it stays there across the road until the first corner
    void holdLane(std::size_t car, double lateral) { memories_[car].startLane = lateral; }
    /// The same for a car that this doesn't plan for now: out of that lane, once it is past the start
    void leaveLane(std::size_t car, double now);
    std::optional<double> lane(std::size_t car) const { return memories_[car].startLane; }
    /// Out of it at once
    void freeLane(std::size_t car) { memories_[car].startLane.reset(); }
    /// What it was about to do
    void forget(std::size_t car);
    /// Nobody counts as slow any more
    void forgetSlow();

    /// From now on, how fast they roll up to the start (m/s): each keeps its place in two lines, as `formUp`
    /// has it. None once the flag is green
    void roll(std::optional<double> pace) { rolling_ = pace; }
    /// It has just turned green: everybody is slow for a while yet
    void green(double now) { greenAt_ = now; }

    // In a race with flags, before `look`, in this order
    /// Yellow flags come out for whom the others have to go round, and go in again
    void raiseYellows(double seconds, double now);
    /// The virtual safety car is out
    /// @param obeyed the player drives behind it as it has to: slow, but nothing is wrong with it
    void hold(bool held, bool obeyed = false) {
        held_ = held;
        obeyed_ = held && obeyed;
    }
    /// Who is so slow that something is wrong with it: under a flag anybody may pass it all the same
    void findSlow(double seconds, double now);
    const YellowZones& yellows() const { return yellows_; }
    bool isSlow(std::size_t car) const { return slow_[car]; }
    /// Beside the road: nobody loses a place there
    bool isOff(const RoadCar& car) const;
    /// The same as `blocks`, but as things are now
    bool standsInWay(std::size_t car, double now) { return judge(car, now); }

    /// To be filled in anew for each frame, always in the same order, before `look`
    std::vector<RoadCar>& cars() { return cars_; }
    /// @param now seconds since the start
    void look(double now);
    /// The leader first: those behind go by what those ahead have just decided
    const std::vector<std::size_t>& order() const { return order_; }

    /// @param calm added to everybody's caution (`IncidentHeat`)
    Course plan(std::size_t car, const RoadDriver& driver, double calm);
    /// The same before a rolling start's green flag: only `line`, `half`, `goal`, `rate` and `cap`
    Course formUp(std::size_t car, const RoadDriver& driver) const;
    /// What the driver made of it, for those behind
    void moves(std::size_t car, double aside, double goal, double rate);

    /// It stands, or crawls, or is all across the road: something to go round
    bool blocks(std::size_t car) const { return blocking_[car]; }
    /// Where the marshals set a car down: on its line, or next to what stands there
    /// @returns metres right of the road's middle
    double setDown(std::size_t car, double now);

private:
    struct Memory {
        std::vector<bool> alongside;
        /// Has got going since the start
        bool launched = false;
        std::optional<double> startLane;
        bool wasInCorner = false;

        /// On this straight
        int covers = 0;
        std::optional<double> covering;

        std::optional<std::size_t> passing;
        double passSide = 0.0;
        /// The side for the corner ahead, 0 for none, and until where along the lap
        double committed = 0.0;
        double committedUntil = 0.0;
        /// A pass called off with the car still out beside another's tail
        std::optional<std::size_t> backingOff;
        double backSide = 0.0;

        struct GoingWide {
            std::size_t car = 0;
            bool wide = true;
            double inside = 0.0;
            double until = 0.0;
        };
        std::optional<GoingWide> goingWide;

        /// And since when
        BatteryUse battery = BatteryUse::Even;
        double batterySince = -std::numeric_limits<double>::infinity();
    };
    /// Where a car will be in the next moments
    static constexpr std::size_t kMoments = 15;
    struct Path {
        bool known = false;
        double line = 0.0;
        struct Moment {
            double travelled = 0.0;
            double line = 0.0;
            /// As far as the road goes
            double edge = 0.0;
        };
        std::array<Moment, kMoments> moments;
    };
    struct Conflict {
        std::size_t moment = 0;
        double lacks = 0.0;
    };
    struct Meeting;
    struct Work;

    std::size_t indexOf(const RoadCar& car) const { return static_cast<std::size_t>(&car - cars_.data()); }
    double ahead(const RoadCar& from, const RoadCar& to) const;
    bool judge(std::size_t car, double now);
    bool queues(const RoadCar& car) const;
    bool isTooSlow(std::size_t car, double now) const;
    bool holdsPlace(const RoadCar& car, const RoadCar& before) const;
    void callOff(Work& w) const;
    const Path& pathOf(std::size_t car);
    double cornerSpeed(const RoadCar& me, double corner) const;

    // In this order
    void lookAround(Work& w);
    void betweenTwo(Work& w) const;
    void lookForCorners(Work& w) const;
    void overtake(Work& w);
    void attack(Work& w, double closing, double reactAhead, double roomLeft, double roomRight,
                double cornerSpeed, double braking);
    void keepPlace(Work& w) const;
    void backOff(Work& w);
    void leaveStart(Work& w) const;
    void yieldCorner(Work& w) const;
    void cover(Work& w) const;
    void letThrough(Work& w) const;
    void goRound(Work& w) const;
    void keepRoom(Work& w) const;
    void checkPath(Work& w);
    std::optional<Conflict> meet(const Meeting& of);

    const Track& track_;
    const RaceClass* class_ = &kGtClass;
    std::vector<RoadCar> cars_;
    std::vector<Memory> memories_;
    std::vector<bool> blocking_;
    std::vector<Path> paths_;
    std::vector<std::size_t> order_;
    std::optional<double> rolling_;
    std::optional<double> greenAt_;
    /// Of the last `look`
    double now_ = 0.0;
    YellowZones yellows_;
    bool held_ = false;
    bool obeyed_ = false;
    /// For how long each has been slow (s)
    std::vector<double> slowFor_;
    std::vector<bool> slow_;
};

} // namespace lcd
