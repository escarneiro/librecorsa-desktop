#pragma once

#include "core/latest.hpp"
#include "sim/cool_down.hpp"
#include "sim/drive_force.hpp"
#include "sim/drive_state.hpp"
#include "sim/online_cars.hpp"
#include "sim/own_race.hpp"
#include "sim/pit_crew.hpp"
#include "sim/player_limits.hpp"
#include "sim/replay.hpp"
#include "sim/traffic.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace lcd {

/// A car as a replay keeps it, without its lap and its race
/// @param id as `ReplayCar::id`
ReplayCar replayCarOf(int id, const DrivenCar& car);
/// Where it was then, for a flashback
DrivenCar::Before placeOf(const ReplayCar& car);

/// How well the simulation keeps time
struct DriveStats {
    std::uint64_t steps = 0;
    /// Steps that were never made, as the thread came too late: the car lost that time
    std::uint64_t missed = 0;
    /// Times it woke later than `DriveThread::kLateMs`, and caught up
    std::uint64_t late = 0;
    double longestDelayMs = 0.0;
    /// Working out one step, as a mean
    double stepMs = 0.0;
};

/// A car that drives by the clock on a thread of its own, however fast or slowly pictures are drawn: one step
/// each `kVehicleStep`. All but the constructor and the destructor is for one other thread, the one that
/// draws.
///
/// The drive depends only on what it is given before each step, not on when the thread wakes.
class DriveThread {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr double kLateMs = 10.0;
    /// Without `set` for this long the car waits: the program hangs or is hidden, and nobody holds the wheel
    static constexpr double kQuietSeconds = 0.25;

    /// On the grid, where it waits for the first `set`. What was asked until then is done before it drives.
    /// @param track has to live as long
    /// @param pace simulated seconds for each real one. Other than 1 is for tests.
    /// @param ground the circuit's model's, if it has one (see DrivenCar); has to live as long
    /// @param others the computer's cars, which wait for `startOthers`
    DriveThread(const CarData& car, const Track& track, double pace = 1.0, Ground* ground = nullptr,
                const Walls* walls = nullptr, const Traffic::Wish& others = {});
    ~DriveThread();
    /// The player's car drives on another physics than V3 (`otherPhysicsFor`), from the start
    bool otherPhysics() const { return otherPhysics_; }
    DriveThread(const DriveThread&) = delete;
    DriveThread& operator=(const DriveThread&) = delete;

    /// What the driver does, from the next step on. Has to be repeated, also when nothing changed. Each gear
    /// change given is made once, even if another `set` comes first.
    /// @param rim the steering wheel's rim as read now (degrees, + to the right), for its force
    void set(const PlayerInput& input, std::optional<double> rim = std::nullopt);
    /// Where the steering wheel's force goes, or nowhere. It is worked out after each step while the player
    /// drives with the wheel, and let go otherwise. The output isn't used once this returns: it is released
    /// first.
    void setForce(ForceOutput* output, const FfbSettings& settings = {});
    /// The force's settings from the next step on, the wheel held as it is (none let go)
    void setForceSettings(const FfbSettings& settings);
    /// The force's meter starts over: the strength is another
    void resetForceMeter();
    /// Does something to the car between two steps, such as putting it on the grid. In the order asked.
    /// @param change runs on the drive's thread, and must not throw
    void ask(std::function<void(DrivenCar&)> change);
    /// The same for the pits' crew, in one order with `ask`
    void askCrew(std::function<void(PitCrew&)> change);
    /// The computer's cars go on, or start anew, all round the lap from the player's car. In one order with `ask`
    void startOthers(std::uint32_t seed, DamageLevel damage);
    /// How strict tyres and rain are, for the player's car and the others
    /// @param coldStarts `DrivenCar::coldStarts`, of the player's car
    void setRealism(const Realism& realism, bool coldStarts);
    /// All to the grid, for a race. In one order with `ask`
    /// @param seed the same one makes the same grid
    /// @param qualified an earlier qualifying's, for the same grid again
    void startRace(std::uint32_t seed, const RaceSetup& setup, const std::optional<Qualified>& qualified = {});
    /// Qualifying from here on: the player drives alone, on a flying lap first. Then the race starts by itself, on
    /// the grid that comes of it. In one order with `ask`; until the first race of this drive
    void startQualifying(double seconds, std::uint32_t seed, const RaceSetup& setup);
    /// The player has had enough of it
    void endQualifying();
    /// Finds out how long a flying lap at full pace takes in this car, beside the drive:
    /// `DriveState::usualLap`
    void measureUsualLap();
    /// The control that calls the tow is held, until told otherwise
    void setTowHeld(bool held) { towHeld_ = held; }
    void setPaused(bool paused);
    /// Back to a moment of the replay, with everybody else, and the drive goes on from there: the player's to
    /// take over, on a lap that doesn't count. What came after it is gone from the replay. In one order with
    /// `ask`; nothing in qualifying, or in a race that isn't on
    /// @param time as `Replay::record`'s
    void flashback(double time);

    /// The other players' cars, in a room: each picture anew, where they are at its moment. No computer's
    /// cars then
    void setOnline(std::vector<OnlineCar> cars, Clock::time_point moment);

    /// To the grid of a room's race, or back into one. In one order with `ask`. Its `run` is in the state
    /// once the car is there
    void startOwnRace(const OwnRace::Start& start);
    /// Of the race last begun by that. Each picture anew
    /// @param lights, starts when the first red light comes on and when the race starts, as far as known
    void setOwnRace(OwnRace::Now now, std::optional<Clock::time_point> lights,
                    std::optional<Clock::time_point> starts);
    /// Race control puts the car into its box; without a pit lane it stands still where it is. In one order
    /// with `ask`
    void sendToBox();
    /// The car isn't in it any more: it goes on where it is, without a race
    void endOwnRace();
    /// Of a room's qualifying, in which the player drives by the host's clock, for the screen
    void setQualifying(const std::optional<QualifyingReading>& reading);

    /// How one of the other cars is driven, by `DriveState::others`' place: always the same
    const DriverProfile& driverOf(std::size_t other) const { return others_.drivers().at(other)->profile(); }

    /// The newest. Stays as it is until the next call of this, `pose` or `others`.
    const DriveState& state();
    /// The car at this moment: the newest state, carried on to it
    CarPose pose(Clock::time_point moment = Clock::now());
    /// The time of the lap at the moment that `pose` shows (s)
    double lapTime(Clock::time_point moment = Clock::now());
    const CarShape& shape() const { return shape_; }

    /// One of the computer's cars
    struct Other {
        /// As `state`'s
        const DriveState* state = nullptr;
        /// As `pose`'s
        CarPose pose;
    };
    /// In their order; none for a car that isn't on the circuit (any more). They point into the newest state,
    /// until the next call of this, `state` or `pose`.
    std::vector<std::optional<Other>> others(Clock::time_point moment = Clock::now());

    /// The drivers of a room's race on its host's computer, in the order they were given; none outside one.
    /// They point into the newest state too
    struct Computer {
        /// None once it is off the road
        std::optional<Other> car;
        RoomComputers::Reading race;
    };
    std::vector<Computer> computers(Clock::time_point moment = Clock::now());

    DriveStats stats() const;

    /// What this run has recorded, for its replay: until its race is over, and from the start in a new run.
    /// The drive waits for `look` if it comes to record meanwhile
    void lookAtReplay(const std::function<void(const Replay&)>& look) const;

private:
    struct Published {
        DriveState drive;
        std::vector<std::optional<DriveState>> others;
        struct Computer {
            std::optional<DriveState> car;
            RoomComputers::Reading race;
        };
        std::vector<Computer> computers;
        /// When the clock was there
        Clock::time_point moment;
        /// The player's car, and those
        bool waits = true;
        bool computersWait = true;
    };

    void run();
    /// @returns whether somebody drives
    bool takeOrders();
    /// @param moment of a step, by its number from the first (seconds since the thread began)
    void drive(std::uint64_t steps, const std::function<double(std::uint64_t)>& moment);
    /// After a step, or with none
    void feel(std::optional<double> moment);
    /// The limiter before a rolling start's green flag, and let go of there
    void rollUp(const Race* race);
    void releaseForce();
    /// What the player steers with now
    std::optional<double> steerInput() const;
    void publish(Clock::time_point moment, bool waits, bool computersWait);
    /// The same while nobody drives the player's car: a room's race goes on without it
    void driveAlone(std::uint64_t steps, const std::function<double(std::uint64_t)>& moment);
    void driveOthers(double moment, bool away, bool held);
    /// The player's car, by one of the computer's
    void hitByComputers();
    void hitBy(int car, double speed);
    void lookAtRace();
    /// What only the drive knows of it, before it is shown
    void finish(RaceState now);
    void beginRace(std::uint32_t seed, const RaceSetup& setup, const std::optional<Qualified>& qualified);
    /// After the player's step
    void qualify();
    /// The session is over: the race, once the others' lap is driven
    void finishQualifying();
    /// Track limits, and speeding in the pits
    void judge(double moment);
    std::optional<PitStops::Asked> stopsAskedBy(const Race* race);
    /// Of the race that the player is in, if it judges them
    std::optional<LimitsRules> limitsRules();
    void judgeOwnRace(double moment);
    /// They count from the start in a new run
    void followRun();
    /// After each step, for the replay
    /// @param moment of the step (seconds since the thread began)
    void record(double moment);
    void forgetReplay();
    void goBackTo(double time);
    /// From the state to a moment (s)
    double later(const Published& than, Clock::time_point moment) const;

    const double pace_;
    const CarShape shape_;
    const Track& track_;
    DrivenCar car_;
    bool otherPhysics_ = false;
    PitCrew crew_;
    Traffic others_;
    /// They are on the circuit
    bool othersOut_ = false;
    /// In a room: one of the host's computer drivers, just now and hard enough to be felt
    bool touchedComputer_ = false;
    OnlineCars online_;
    DriveState::Touched touched_;
    std::uint64_t placements_ = 0;
    CoolDown coolDown_;
    struct Session {
        QualifyingClock clock;
        UsualLap usual;
        /// Of its race
        std::uint32_t seed;
        RaceSetup setup;
        bool ended = false;
    };
    std::unique_ptr<Session> session_;
    /// `measureUsualLap`'s, also after it is done
    std::unique_ptr<UsualLap> measured_;
    std::optional<OwnRace> own_;
    std::optional<QualifyingReading> qualifying_;
    PlayerLimits limits_;
    /// The run they count in (`PitCrew::runs`)
    std::uint64_t run_ = 0;
    /// As last worked out, and when (in steps)
    std::shared_ptr<const RaceState> race_;
    std::uint64_t raceSeen_ = 0;
    /// What `race_` was made of
    std::shared_ptr<const RaceState> raceFrom_;
    PlayerInput input_;
    std::uint64_t steps_ = 0;

    /// Held for a moment by either side
    mutable std::mutex replayLock_;
    Replay replay_;
    // Of the drive's thread alone
    MomentWatch moments_;
    MomentWatch::Player touchedSoFar_;
    /// Of one recording
    std::vector<ReplayCar> recordedCars_;
    std::vector<std::optional<double>> bests_;
    /// What was broken on the player's car outside a race, whenever that changed, by the replay's time
    std::vector<std::pair<double, CarDamage::Parts>> brokenSince_;
    /// Steps since the recording began
    std::uint64_t recorded_ = 0;

    /// Held only for a moment by either side
    std::mutex orders_;
    PlayerInput given_;
    std::optional<Clock::time_point> givenAt_;
    std::optional<double> givenRim_;
    std::vector<std::function<void()>> asked_;
    std::optional<std::pair<std::vector<OnlineCar>, double>> onlineGiven_;
    std::optional<OwnRace::Now> ownGiven_;
    std::atomic<bool> towHeld_ = false;

    std::atomic<bool> paused_ = false;
    std::atomic<bool> stopping_ = false;
    Latest<Published> published_;

    /// Held by the drive's thread while it uses the output
    std::mutex forceLock_;
    ForceOutput* forceOutput_ = nullptr;
    DriveForce force_;
    /// The output plays
    bool feeling_ = false;
    RimPath rim_;
    const Clock::time_point began_ = Clock::now();

    std::atomic<std::uint64_t> made_ = 0;
    std::atomic<std::uint64_t> missed_ = 0;
    std::atomic<std::uint64_t> late_ = 0;
    std::atomic<double> longestDelayMs_ = 0.0;
    std::atomic<double> busySeconds_ = 0.0;
    std::thread thread_;
};

} // namespace lcd
