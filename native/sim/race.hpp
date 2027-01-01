#pragma once

#include "sim/computer_drivers.hpp"
#include "sim/dice.hpp"
#include "sim/lap_marks.hpp"
#include "sim/qualifying.hpp"
#include "sim/race_incidents.hpp"
#include "sim/race_order.hpp"
#include "sim/race_setup.hpp"
#include "sim/race_start.hpp"
#include "sim/race_timing.hpp"
#include "sim/track_limits.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcd {

/// A race as its screens show it
struct RaceState {
    enum class Phase {
        /// Everybody stands on the grid
        Lights,
        Racing,
        /// For the player: the others may still be out
        Finished
    };
    Phase phase = Phase::Lights;
    /// Red ones, of five
    int lights = 0;
    /// After qualifying the grid stands for a while before the first of them, to be read: so long yet (s)
    std::optional<double> gridFor{};
    struct Qualifier {
        /// As `Standing`'s
        std::size_t car = 0;
        bool player = false;
        /// ms
        std::optional<double> lap{};
    };
    /// Who qualified where, the first on the grid first; nobody without qualifying
    std::vector<Qualifier> qualifiers{};
    /// What the grid was made of
    std::optional<Qualified> qualified{};
    /// Seconds since the start
    double now = 0.0;
    /// In a room: passing a detection point now would let the player open the flaps
    bool earnsFlaps = false;
    /// And this one the overtake mode of 2026
    bool earnsOvertake = false;
    /// On the way to a rolling start's green flag
    std::optional<Formation> formation{};
    /// The player holds the car at the lights by the clutch
    bool byHand = false;
    /// The player's limiter holds the car to the formation's speed
    bool limited = false;
    /// Added to the player's race for the start so far (s), and whether it was far too soon or too fast
    double startPenalty = 0.0;
    bool bigPenalty = false;
    /// The player moved before the lights went out. Its penalty comes once they are
    bool jumped = false;
    /// From the lights to the player's first move (whole ms)
    std::optional<double> reaction{};

    struct Standing {
        /// Its place in the field: the computer's drivers in their order, then the player
        std::size_t car = 0;
        bool player = false;
        int lap = 1;
        /// Seconds behind the leader, and behind the one before it
        double gap = 0.0;
        std::optional<double> interval{};
        bool finished = false;
        bool out = false;
        bool disqualified = false;
        std::optional<OutReason> why{};
        /// Whole milliseconds
        std::optional<double> best{};
        std::optional<double> last{};
        double penalty = 0.0;
        /// Along the lap (m)
        double s = 0.0;
        bool inPits = false;
        CompoundSlot tyres = CompoundSlot::Soft;
        /// Metres since the line at the start
        double distance = 0.0;
        /// Where it started from, 0 for the front
        std::size_t grid = 0;
        int stops = 0;
        struct Box {
            /// The crew's work (s)
            double done = 0.0;
            double total = 0.0;
        };
        /// Standing in its box
        std::optional<Box> box{};
    };
    /// The leader first
    std::vector<Standing> order;
    /// The player's among them, 1 for the leader; of nobody's, 0
    std::size_t position = 0;
    /// The player's, or the leader's without one
    int lap = 1;
    /// None in a race over a time that isn't up yet
    std::optional<int> laps{};
    /// Of a race over a time (s)
    std::optional<double> timeLeft{};
    Splits splits;
    // For the player: the flag where it is, who is about to lap it, the virtual safety car, and the place that
    // it has to give back
    Yellow yellow = Yellow::None;
    std::optional<BlueFlags::Shown> blue{};
    std::optional<SafetyCar::Shown> safetyCar{};
    std::optional<YellowPasses::Shown> owed{};
    /// What race control says now, the newest first
    std::vector<RaceCall> calls;
    // All of the race's, for the player's own account of it
    std::vector<RaceIncidents::PlayerCall> playerCalls{};
    LapMarks marks{};
    /// Once the player has finished, or is out
    std::vector<RaceResult> results;
    /// They don't change any more
    bool closed = false;
    /// The one that a room's race director shows over the whole race. A virtual safety car is `safetyCar`, as
    /// in any race, and under a yellow or red one `yellow` is out too
    struct DirectorFlag {
        enum class Kind { FullCourseYellow, Red, Chequered };
        Kind kind = Kind::FullCourseYellow;
        /// Green comes in so long (s)
        std::optional<double> greenIn{};
        /// km/h
        int limit = 0;
        /// The player's car is
        bool tooFast = false;
        /// The last one
        int lap = 0;

        bool operator==(const DirectorFlag&) const = default;
    };
    std::optional<DirectorFlag> directorFlag{};
    /// What the player has to serve in the pits first
    struct ToServe {
        bool stops = false;
        /// To stand (s)
        double seconds = 0.0;
        /// 0 for this lap
        int laps = 0;
        /// After it
        int more = 0;

        bool operator==(const ToServe&) const = default;
    };
    std::optional<ToServe> toServe{};
    // In a room: it is one of its races, and the results are its host's, not this computer's own
    bool online = false;
    bool official = false;
};

/// Against the computer's drivers: puts them all on the grid, starts them, counts their laps and says who is
/// where (the race of the web's `AiOpponentField`).
class Race {
public:
    /// @param field its drivers have their cars, but haven't started. Has to live as long. Its `playerDamage`
    /// may put the player out
    Race(DriverField& field, const Track& track) : field_(field), track_(track) {}

    /// Everybody goes to the grid
    /// @param seed the same one makes the same grid and the same race
    /// @param player nullptr without one. Has to live until the next start
    /// @param qualified makes the grid, whatever the setup says of it
    void start(const RaceSetup& setup, std::uint32_t seed, Weather* weather = nullptr,
               DrivenCar* player = nullptr, const std::optional<Qualified>& qualified = {});
    /// The player's car stands on the grid in its next step: under the lights
    bool holdsPlayer() const { return phase_ == RaceState::Phase::Lights; }
    /// But with its engine running, for its driver to let go of (`DrivenCar::heldOnGrid`). Otherwise it
    /// makes no step at all
    bool byHand() const { return setup_.byHand && setup_.start == RaceSetup::Start::Standing; }
    /// The grid stands to be read, before the lights: nobody drives yet, by hand or not
    bool gridStands() const { return gridFor_ > 0.0; }
    /// Before a rolling start's green flag, how fast everybody goes (m/s)
    std::optional<double> formationPace() const;
    /// The player's own, before each step
    LaunchPedals pedals;
    /// One step for all but the player, whose car has made its own
    void drive(double seconds, Weather* weather = nullptr);
    /// Everybody back to an earlier moment while the player races, and the race goes on from there:
    /// `DriverField::goBack`. Race control's penalties stay
    void goBack(double seconds, std::span<const std::optional<DriverField::Before>> cars);
    /// The player's car can't go on
    void playerOut(OutReason why);
    /// The player's track limits so far: s to add to its race, and whether that is over for them
    void judgeLimits(double penalty, bool disqualified);
    /// Another penalty for the player
    /// @param limit km/h, for speeding in the pits
    void penalise(double seconds, RaceFault why, double limit = 0.0);
    /// What it asks of everybody's stops; none on a circuit without a pit lane
    const std::optional<RaceStops>& stops() const { return field_.stops; }
    /// The player's so far. At its flag, those that it still owes cost it time
    void judgeStops(int made, const CompoundsUsed& used);
    /// 1 for the leader
    std::optional<std::size_t> playerPosition() const { return around().position; }
    /// The same with all the others, for the track limits
    struct Around {
        std::optional<std::size_t> position{};
        std::vector<LimitsRival> rivals{};
        /// One of them has just touched the player's car, hard enough to be felt
        bool touched = false;
    };
    Around around() const;
    /// 1 for the first
    int playerLap() const;
    /// More care of a driver after a mistake that was called
    double caution(std::size_t car) const { return stewards_.caution(car, now_); }

    RaceState::Phase phase() const { return phase_; }
    const RaceSetup& setup() const { return setup_; }
    /// Red ones, of five
    int lights() const;
    bool playerIsOut() const { return playerOut_.has_value(); }
    /// Seconds since the lights went out
    double now() const { return now_; }
    /// Each car's place at the start, 0 for the front, as in `RaceState`
    const std::vector<std::size_t>& grid() const { return grid_; }
    /// The gaps' changes are since the last calls: a few times a second is enough
    RaceState state();

private:
    void lineUp(std::uint32_t seed, const std::optional<Qualified>& qualified);
    /// Everybody gets the fuel for it, unless somebody's tank is too small or can't be told
    void fillUp();
    /// The leader is near the last line, as far as anybody knows
    bool isClosing() const;
    /// How many laps there are as far as anybody knows now
    double lapsToRun(double now);
    std::vector<Racer> racers() const;
    Racer racer(std::size_t car) const;
    /// As much of a race as anybody drives
    int mostLaps() const;
    void askForStops();
    /// At a car's flag
    void judgeStops(std::size_t car, int made, const CompoundsUsed& used);
    void formUp(const Weather* weather);
    /// Until the first car is at the line, or something is wrong
    void watchFormation(double seconds);
    void green(bool atOnce = false);
    /// A frame of the player's own start
    void judgeStart(double seconds, bool lit);
    double distanceOf(std::size_t car) const;
    int lapAt(double distance) const;
    const DrivenCar& carOf(std::size_t car) const;
    /// Since the lights went out, until it has finished or is out
    bool playerRaces() const;
    /// @returns whether it was still racing
    bool retire(OutReason why);

    DriverField& field_;
    const Track& track_;
    RaceSetup setup_;
    DrivenCar* player_ = nullptr;
    std::optional<std::uint32_t> seed_;
    /// For the lights
    Dice dice_;
    RaceState::Phase phase_ = RaceState::Phase::Lights;
    double lightsFor_ = 0.0;
    double gridFor_ = 0.0;
    std::optional<Qualified> qualified_;
    std::vector<RaceState::Qualifier> qualifiers_;
    /// All five are lit for so long (s)
    double hold_ = 0.0;
    double now_ = 0.0;
    std::optional<OutReason> playerOut_;
    /// Of a race over a time, once that is up
    std::optional<int> lastLap_;
    std::vector<std::size_t> grid_;
    /// Of whom the stops were judged
    std::vector<bool> stopsJudged_;
    /// By the car's own name: a restart measures nothing again
    std::map<std::string, std::optional<FuelLap>> fuelLaps_;
    std::optional<Formation> formation_;
    /// Of a rolling start: how fast everybody rolled (m/s), and when the flag was green
    std::optional<double> rolled_;
    std::optional<double> greenAt_;
    /// The first car hardly moves, for so long (s), and the longest that this may take
    double stalled_ = 0.0;
    double formsFor_ = 0.0;
    JumpWatch jump_;
    /// Its penalty comes after the lights
    bool jumpWaits_ = false;
    ReactionWatch reaction_;
    FormationWatch tooFast_;
    /// For the start
    double penalty_ = 0.0;
    RaceIncidents stewards_;
    /// For track limits
    double limitsPenalty_ = 0.0;
    bool disqualified_ = false;
    GapTimer gaps_{10.0};
    PlayerSplits playerSplits_;
};

/// What the drivers are called in a race: by their own codes, but for one who has the player's
std::vector<std::string> raceCodes(std::size_t drivers, std::string_view player);

} // namespace lcd
