#pragma once

#include "sim/car_damage.hpp"
#include "sim/cars_together.hpp"
#include "sim/dice.hpp"
#include "sim/driven_car.hpp"
#include "sim/driver_hands.hpp"
#include "sim/driver_tuning.hpp"
#include "sim/flap_race.hpp"
#include "sim/lap_clock.hpp"
#include "sim/pit_run.hpp"
#include "sim/race_incidents.hpp"
#include "sim/race_stops.hpp"
#include "sim/race_timing.hpp"
#include "sim/racecraft.hpp"
#include "sim/section_learning.hpp"
#include "sim/traffic_plan.hpp"

#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// The computer's drivers in a field of cars (the web's `AiOpponentField` in `ai-opponents.ts`). Each has a
/// pace, good and bad laps, corners that it brakes too late for, and hands that lose the car after a knock.
/// Its car's own autopilot finds the way round, and a `TrafficPlan` the way past the others.
///
/// The web's drive plans are left out: no car that runs here has one.
namespace lcd {

struct DriverProfile {
    /// Three letters, on boards and maps
    std::string code;
    /// 0xRRGGBB
    std::uint32_t colour = 0;
    /// Share of the car's limits that it drives at, at the usual skill
    double pace = 1.0;
    /// From -1, waits for a clear gap, to 1, throws the car in
    double aggression = 0.0;
    /// Added to how alike its laps are
    double steadiness = 0.0;
};
/// Made up, in the order of a grid: the web's five regulars, then its reserves
std::span<const DriverProfile> driverProfiles();

/// One driver and its car. A `DriverField` takes them all through each frame, in the order of the functions
/// here
class ComputerDriver {
public:
    /// The corners of a circuit, which all drivers on it share
    struct Circuit {
        explicit Circuit(const Track& track);
        std::optional<std::size_t> cornerAt(double s) const;

        const Track& track;
        std::vector<LapSection> corners;

    private:
        /// By every 5 m, the web's grid
        std::vector<std::optional<std::size_t>> at_;
    };
    /// @param car has to live as long, on the circuit, and is given over to the autopilot
    ComputerDriver(DrivenCar& car, const Circuit& circuit, const DriverProfile& profile, double skill);

    void setSkill(double skill);
    /// Of the race that it is in
    void setClass(const RaceClass& to);
    double skill() const { return skill_; }

    /// Before its first frame, once its car is where it starts from: at rest on the grid, or rolling anywhere
    /// @param seed of the race. The same one makes the same race
    /// @param standing it waits for a start, and takes its time to react
    /// @param stops the race's, with a pit lane. Has to live until the next start
    /// @param box of the lane's, for its own
    void ready(std::uint32_t seed, int race, bool standing, DamageLevel damage, RaceStops* stops = nullptr,
               std::size_t box = 0);
    /// The laps of those that the race asks for
    void planStops();
    /// Its lap's form. After `ready`, once the car feels the weather
    void newLap();

    /// The weather around the car, which sweeps the road dry; and which tyres it calls for. Those go on at
    /// once at the start; later on in the pits, or without a race's pit lane once they were called for long enough
    /// @param called what the water on the line calls for
    void feel(Weather& weather, std::optional<CompoundSlot> called, double seconds);
    // With a race's pit lane
    /// What the water on the line calls for, in the order of the race: 0 for the leader
    void hearWeather(double lineWater, std::size_t rank, double now);
    /// Whether it turns into the lane now, and is off the road from here on
    bool turnsIn(double now);
    /// Through the lane, instead of `drive`
    /// @param clear nobody comes up to where the lane rejoins the road
    void drivePits(double seconds, double now, bool clear);
    /// Until it is back on the road nobody races it, or touches it
    bool inPits() const { return stops_.run.has_value(); }
    struct Stops {
        /// In these laps, of those that the race asks for
        std::vector<int> planned;
        /// It comes in the next time round
        std::optional<StopOrder> wanted;
        std::optional<PitRun> run;
        int made = 0;
        /// The laps it had done as it last left the pits
        int since = 0;
        CompoundsUsed used;
        /// `Vehicle::tyreWear` as its lap began
        double wear = 0.0;
        std::size_t box = 0;
    };
    const Stops& stops() const { return stops_; }

    /// The car as the others see it
    RoadCar seen() const;
    /// For its plan among them
    RoadDriver mind(const Weather* weather) const;
    /// How fast to go, and where across the road
    /// @param course from its `mind`
    /// @param now seconds since the start
    void follow(const Course& course, double inWeather, double seconds, double now);
    /// The same before a rolling start's green flag
    /// @param course from `TrafficPlan::formUp`
    void formUp(const Course& course, double inWeather, double seconds);
    /// The flag is green: goes on as before until it reacts
    /// @param pace of the rolling start (m/s)
    /// @param grid where it started from, 0 for the front
    void green(double now, double pace, std::size_t grid);
    /// @param now seconds since the start
    /// @param clear as `DriverHands::drive`
    void drive(double seconds, double now, bool clear);
    /// Another car touched it
    /// @param speed how fast they closed on each other (m/s)
    /// @param held whose wheel and pedals a startled driver holds on to
    /// @returns what that broke, as `CarDamage::Report::severity`
    std::optional<double> touched(const CarTouch::Side& how, double speed, const ComputerDriver& held);
    /// How often another car did, once a step
    std::uint64_t touches() const { return touches_; }
    /// What became of it so far
    struct Fate {
        CarDamage::Parts damage;
        std::optional<double> retiredAt{};
        bool removed = false;

        bool operator==(const Fate&) const = default;
    };
    Fate fate() const { return {damage_.parts(), retiredAt_, removed_}; }
    /// Back to an earlier moment
    /// @param was of then
    /// @param to where it was; none for a car that wasn't on the circuit
    /// @param distance as `LapClock::distance` was
    /// @param now that moment (seconds since the start)
    void goBack(const Fate& was, const std::optional<DrivenCar::Before>& to, std::optional<double> distance,
                double now);
    /// It stands about: goes on, or waits for the marshals
    /// @returns whether they are to move it (`moved`)
    bool stuck(double seconds);
    /// @param lateral where they set it down, metres right of the road's middle
    void moved(double lateral);
    /// What this frame did to the car, what it teaches, and the laps
    /// @param heat what happens to it makes everybody careful
    /// @param finish when its race is over
    struct Broken {
        /// By a barrier, as `CarDamage::Report::severity`
        std::optional<double> wall{};
        /// It is out of the race
        bool out = false;
    };
    Broken judge(double seconds, double now, const LapClock::Finish& finish, IncidentHeat& heat);
    /// Its race turns out to have ended after so many laps
    void finishAfter(int laps) { clock_.finishAfter(laps); }
    /// A car touched it that is driven elsewhere: what that broke
    void bumped(const CarDamage::Hit& hit);

    DrivenCar& car() const { return car_; }
    const DriverProfile& profile() const { return profile_; }
    const DriverHands& hands() const { return hands_; }
    const SectionLearning& learning() const { return learning_; }
    const CarDamage& damage() const { return damage_; }
    const LapClock& clock() const { return clock_; }
    /// Metres right of its line, for its start lane and other cars
    double aside() const { return aside_; }
    /// Where on the way there it is going to, and how fast (m, m/s)
    double goal() const { return goal_; }
    double rate() const { return rate_; }
    /// Of the car's limits, in this lap
    double pace() const { return pace_; }
    /// The same before a lap's own form
    double usualPace() const { return basePace_; }
    /// Added to its aggression: how hard this race is
    double boldness = 0.0;
    /// Added to its caution, after a mistake that race control called
    double careful = 0.0;
    double skillCaution() const { return level_.caution; }
    /// Out of the race, and taken away once it has stood for some seconds: nobody can touch it any more
    bool retired() const { return retiredAt_.has_value(); }
    bool removed() const { return removed_; }
    /// Seconds since the start
    std::optional<double> retiredAt() const { return retiredAt_; }

    struct Tally {
        int spins = 0;
        int mistakes = 0;
        /// By marshals too
        int recoveries = 0;
        int marshals = 0;
    };
    const Tally& tally() const { return tally_; }

private:
    enum class Mistake { Lockup, MissedApex, ExitSnap };
    struct TyreCall {
        CompoundSlot wanted = CompoundSlot::Soft;
        double waited = 0.0;
        /// The one for a dry road
        CompoundSlot slick = CompoundSlot::Soft;
    };

    HandledCar handled() const;
    double lineHere() const;
    void retune();
    void chooseTyres(CompoundSlot called, double seconds);
    double tyreGrip() const;
    double coldPace() const;
    /// What others' wakes leave of its downforce
    void noteWake();
    /// As its lap begins
    void planStop();
    /// With the one it is on; and those in which it can still stop
    int lapsLeft() const;
    int stopLapsLeft() const;
    CompoundSlot nextTyres() const;
    /// Over to the side of the way in, as `aside`
    std::optional<double> asideForPits(double seconds, double now) const;

    DrivenCar& car_;
    const Circuit& circuit_;
    DriverProfile profile_;
    const RaceClass* class_ = &kGtClass;
    double skill_ = kUsualSkill;
    SkillLevel level_;
    Dice dice_;
    Dice damageDice_;
    DriverHands hands_;
    SectionLearning learning_;
    CarDamage damage_;
    LapClock clock_;
    /// Of the car's limits: the driver's own, and this lap's
    double basePace_ = 1.0;
    double pace_ = 1.0;
    /// More of the brakes kept in reserve, by corner
    std::vector<float> late_;
    std::optional<std::size_t> mistakeAt_;
    Mistake mistake_ = Mistake::MissedApex;
    /// The car's own speeds that the target was made from
    std::optional<std::uint64_t> ownVersion_;
    BrakingBySpeed braking_{};
    /// Seconds after the start
    double reacts_ = 0.0;
    struct Rolling {
        double pace;
        double until;
    };
    std::optional<Rolling> rolling_;
    double aside_ = 0.0;
    double goal_ = 0.0;
    double rate_ = 0.0;
    /// An error under pressure, and until when there is no other (s)
    std::optional<Slip> slip_;
    double calmUntil_ = 0.0;
    /// Another car touched it in this frame
    bool touched_ = false;
    std::uint64_t touches_ = 0;
    std::optional<TyreCall> tyres_;
    RaceStops* race_ = nullptr;
    Stops stops_;
    /// The last step's downforce behind other cars, of its own
    double wakeShare_ = 1.0;
    std::uint64_t wallHits_ = 0;
    double stuck_ = 0.0;
    std::optional<double> retiredAt_;
    bool removed_ = false;
    Tally tally_;
};

/// The share of its dry pace that a driver takes a car round at in this weather, on the tyres that it has
double paceIn(const Weather& weather, const DrivenCar& car, const Track& track);
/// A driver's on a usual lap, of the autopilot's at its quickest
double paceAtSkill(const DriverProfile& profile, double skill);

/// All of them on one circuit, among whom the player may be
class DriverField {
public:
    explicit DriverField(const Track& track);

    /// Before `start`
    ComputerDriver& add(DrivenCar& car, const DriverProfile& profile, double skill = kUsualSkill);
    /// Everyone is where they start from
    /// @param standing for a start from the grid; otherwise they are on their way
    /// @param weather for all, or none: dry
    /// @param player nullptr without one. Has to live until the next start. While its autopilot drives, it
    /// races by the others' rules, but neither passes nor covers
    void start(std::uint32_t seed, bool standing, DamageLevel damage = DamageLevel::Reduced,
               Weather* weather = nullptr, DrivenCar* player = nullptr);
    /// One step for all of them. After the player's, if there is one, and after the weather went on. The
    /// player feels the air behind the others from its next step on, and their touch at once
    /// @param laps after so many, or once somebody has done them, a car's race is over at the line. It goes
    /// on as before, but for the errors of a driver under pressure
    void drive(double seconds, Weather* weather = nullptr,
               double laps = std::numeric_limits<double>::infinity());
    /// A race's, with a pit lane: its drivers make them. Before `start`
    std::optional<RaceStops> stops;
    /// The drivers look at the weather in the next `drive`: `order` is wanted for it, the cars as the race has them,
    /// the leader first, the player's last of the numbers
    bool looksAtWeather(double seconds) const { return stops && now_ + seconds >= stops->nextLook; }
    std::vector<std::size_t> order;
    /// How many laps there are, as far as anybody knows in the next `drive`
    int raceLaps = 0;
    /// How long a lap may take the first of the drivers (s)
    double lapSeconds();
    /// Race control watches the next `drive`, with flags. In a race it always does
    struct Watch {
        /// For when the virtual safety car goes in
        Dice& dice;
        /// Not before a rolling start's green flag, and until the player has finished or is out
        bool racing = true;
        /// The leader is near its last line
        bool closing = false;
    };
    std::optional<Watch> watch;
    /// What the player did under the flags. After `drive`
    /// @param racing the player's race goes on
    std::vector<RaceCall> judgePlayer(double seconds, bool racing);
    /// Another player's car, in a race of some computers: driven elsewhere, and placed anew before each
    /// `drive`
    struct Guest {
        /// Of its race only `grid` counts here, and where it is in it as it comes (back) on the road
        RoadCar seen;
        WakeCar air;
        /// None for a car that nobody knows here
        std::shared_ptr<const CarData> car;
    };
    /// For such a race, before `start`: no flags, and whoever holds the race tells its clock
    struct Shared {
        /// As many as may ever come
        std::size_t guests = 0;
        /// Whether two of the cars here can touch each other now, by their numbers: the player's is the last
        std::function<bool(std::size_t, std::size_t)> touch{};
        /// The race's time in the next `drive` (s), and whether somebody has taken the flag
        double now = 0.0;
        bool flag = false;
        /// The player's car isn't driven now: for the others it isn't there
        bool playerAway = false;
        /// The race director's virtual safety car is out
        bool safetyCar = false;
    };
    std::optional<Shared> shared;
    /// @param guest none while it isn't on the road
    void setGuest(std::size_t place, const std::optional<Guest>& guest);
    /// By `setGuest`'s places
    const LapClock& guestClock(std::size_t place) const { return guests_.at(place).clock; }
    /// Without any driver again
    void clear();
    /// What the last `drive` has to say of the virtual safety car
    const std::vector<RaceCall>& calls() const { return calls_; }
    // While the player's race goes on: the flag where its car is, for somebody else's trouble, and who is
    // about to lap it
    Yellow playerYellow() const;
    /// This driver's car is something to go round, as things are now
    bool standsInWay(std::size_t driver) { return plan_.standsInWay(driver, now_); }
    std::optional<BlueFlags::Shown> playerBlue() const;
    const SafetyCar& safetyCar() const { return safetyCar_; }
    const YellowPasses& passes() const { return passes_; }
    /// All that are out
    const YellowZones& yellows() const { return plan_.yellows(); }
    /// Everybody rolls up to the start at this speed (m/s), in the order of the grid: no racing yet
    /// @param grid each car's place, the player's last
    void roll(double pace, std::vector<std::size_t> grid);
    /// Put back so near to the line that there is no more of that
    void stopRolling();
    /// And is let go
    /// @param now of the race (s)
    /// @param atOnce somebody was put elsewhere, so there is no start to speak of
    void green(double now, bool atOnce);
    /// Instead of `drive`, while everybody waits for the start: the player's autopilot, if that is to drive,
    /// stays in its lane
    void hold();
    /// Where a car was at an earlier moment
    struct Before {
        DrivenCar::Before place;
        /// As `LapClock::distance`
        std::optional<double> distance{};
    };
    /// Everybody back to an earlier moment of the race, and it goes on from there. The player's car is there
    /// already; what is broken on it is put back here
    /// @param cars as they were, the player's last; none for one that wasn't on the circuit
    void goBack(double seconds, std::span<const std::optional<Before>> cars);
    /// Otherwise its autopilot, if that drives, only keeps off the cars ahead: the player's race is over
    bool playerRaces = true;
    /// The player's car is out of the race
    /// @param crashed it can't go on, which the others take as a warning
    void retirePlayer(bool crashed = true);
    /// The player's own, for the others' touch to break; without one `playerHits` only tells of it
    CarDamage* playerDamage = nullptr;
    /// Its autopilot's, as `ComputerDriver::boldness`
    double playerBoldness = 0.0;
    /// What a barrier broke on it in this step, as `CarDamage::Report::severity`. Before `drive`
    std::optional<double> playerWall;

    const std::vector<std::unique_ptr<ComputerDriver>>& drivers() const { return drivers_; }
    /// What the others did to the player's car in the last step
    const std::vector<CarDamage::Hit>& playerHits() const { return playerHits_; }
    /// What happened on the road in it, for race control
    const std::vector<Incident>& incidents() const { return incidents_; }
    /// How far the player's car is
    const LapClock& playerClock() const { return playerClock_; }
    /// Seconds since the start
    double now() const { return now_; }
    /// When everybody was where, by their numbers
    const SplitTimer& splits() const { return splits_; }

private:
    struct Placed {
        std::optional<Guest> guest;
        LapClock clock;
        const OwnPace* pace = nullptr;
    };
    struct Seen {
        double s = 0.0;
        double lateral = 0.0;
        double forwards = 0.0;
    };
    // The flaps of those cars that have some
    /// Race control's word at a detection point
    bool mayOpenFlaps(std::size_t car) const;
    bool racesOn(std::size_t car) const;
    bool isInRace(std::size_t car) const;
    const LapClock& clockOf(std::size_t car) const;
    /// Whether they are kept shut, and what there is to say of it
    void barFlaps(const Weather* weather);
    void barFlaps(DrivenCar& car, std::size_t number) const;
    int leaderLaps() const;
    /// Everybody's, by their numbers: the player's after the drivers', then the guests'; none for one that
    /// isn't on the road
    std::vector<std::optional<Seen>> everybody() const;
    std::size_t playerPlace() const { return drivers_.size(); }
    bool playerThere() const { return player_ != nullptr && !(shared && shared->playerAway); }
    /// Nobody is beside the car, or comes up behind it
    bool clearBehind(const DrivenCar& car) const;
    /// Nobody comes up to where the pit lane rejoins the road
    bool pitExitClear(const DrivenCar& car) const;
    /// Not taken away, and not in the pits
    bool onRoad(std::size_t car) const;
    void lookAtWeather(const Weather* weather);
    /// Who is on the road, and the air behind them
    void stirAir();
    void lookAtRoad();
    /// The player's autopilot among the others
    void guidePlayer(const Weather* weather, double seconds);
    /// The same after its race
    void keepPlayerOff(double seconds);
    /// Somebody has taken the flag
    bool flagIsOut() const;
    /// Yellow flags and the virtual safety car
    void raiseFlags(double seconds, const Watch& with);
    void touch(const CarTouch& touch);
    const OwnPace& paceOf(const CarData& car);
    /// Of a car that this version doesn't have
    const OwnPace& paceOfUnknown();

    SplitTimer splits_;
    WetLockout wetFlaps_;
    bool raceOn_ = false;
    ComputerDriver::Circuit circuit_;
    std::vector<std::unique_ptr<ComputerDriver>> drivers_;
    CarsTogether together_;
    TrafficPlan plan_;
    const RaceClass* class_ = &kGtClass;
    IncidentHeat heat_;
    /// The player's last; nullptr for one that isn't there
    std::vector<DrivenCar*> cars_;
    /// Of each car, and by model
    std::vector<const OwnPace*> paces_;
    std::map<std::string, OwnPace, std::less<>> pacesByModel_;

    DrivenCar* player_ = nullptr;
    std::vector<Placed> guests_;
    LapClock playerClock_;
    /// Metres right of its line. None while the player drives
    std::optional<double> playerAside_;
    bool playerRetired_ = false;
    std::vector<CarDamage::Hit> playerHits_;
    std::vector<Incident> incidents_;

    SafetyCar safetyCar_;
    YellowPasses passes_;
    BlueFlags blue_;
    std::vector<RaceCall> calls_;

    /// What had become of everybody, whenever that changed, for `goBack`
    struct Fates {
        double at = 0.0;
        std::vector<ComputerDriver::Fate> drivers;
        CarDamage::Parts player;
    };
    void remember();
    std::deque<Fates> fates_;

    double now_ = 0.0;
    int races_ = 0;
    /// m/s, before a rolling start's green flag
    std::optional<double> rolling_;
    std::vector<std::size_t> grid_;
};

} // namespace lcd
