#pragma once

#include "sim/car_damage.hpp"
#include "sim/cars_together.hpp"
#include "sim/dice.hpp"
#include "sim/driven_car.hpp"
#include "sim/driver_hands.hpp"
#include "sim/driver_tuning.hpp"
#include "sim/section_learning.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// The computer's drivers in a field of cars (the web's `AiOpponentField` in `ai-opponents.ts`). Each has a
/// pace, good and bad laps, corners that it brakes too late for, and hands that lose the car after a knock.
/// Its car's own autopilot finds the way round.
///
/// For later: other cars in the way (8.9), the race with its laps, start and flags (8.10 to 8.14), and stops
/// (8.16). The web's drive plans are left out: no car that runs here has one.
namespace lcd {

struct DriverProfile {
    /// Three letters, on boards and maps
    std::string_view code;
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

/// Of a car in a race: how far it is, and its laps (the web's `LapClock`)
class LapClock {
public:
    explicit LapClock(double length) : length_(length) {}

    /// On the grid, or wherever it starts. Behind the line its distance is negative
    void start(double s);
    /// @param now seconds since the start
    /// @returns whether it has just completed a lap
    bool update(double s, double now);

    /// Metres since the line at the start
    double distance() const { return distance_; }
    double startedAt() const { return startedAt_; }
    int laps() const { return laps_; }
    /// The place that it was last told of
    double lastPlace() const { return s_; }
    // Seconds. Without laps too short to be one
    std::optional<double> last() const { return last_; }
    std::optional<double> best() const { return best_; }

private:
    double length_;
    double s_ = 0.0;
    double distance_ = 0.0;
    double startedAt_ = 0.0;
    double lapFrom_ = 0.0;
    int laps_ = 0;
    std::optional<double> last_;
    std::optional<double> best_;
};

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
    double skill() const { return skill_; }

    /// Before its first frame, once its car is where it starts from: at rest on the grid, or rolling anywhere
    /// @param seed of the race. The same one makes the same race
    /// @param standing it waits for a start, and takes its time to react
    void ready(std::uint32_t seed, int race, bool standing, DamageLevel damage);
    /// Its lap's form. After `ready`, once the car feels the weather
    void newLap();

    /// The weather around the car, which sweeps the road dry; and which tyres it calls for. Those go on at
    /// once, at the start or later on (for 8.16: in the pits)
    /// @param called what the water on the line calls for
    void feel(Weather& weather, std::optional<CompoundSlot> called, double seconds);
    /// How fast to go, and where across the road
    void plan(const Weather* weather, double seconds);
    /// @param now seconds since the start
    /// @param clear as `DriverHands::drive`
    void drive(double seconds, double now, bool clear);
    /// It stands about: goes on, or waits for the marshals
    /// @returns whether they are to move it (`moved`)
    bool stuck(double seconds);
    void moved();
    /// What this frame did to the car, what it teaches, and the laps
    void judge(double seconds, double now);

    DrivenCar& car() const { return car_; }
    const DriverProfile& profile() const { return profile_; }
    const DriverHands& hands() const { return hands_; }
    const SectionLearning& learning() const { return learning_; }
    const CarDamage& damage() const { return damage_; }
    const LapClock& clock() const { return clock_; }
    /// Metres right of its line, for its start lane and other cars
    double aside() const { return aside_; }
    /// Out of the race, and taken away once it has stood for some seconds: nobody can touch it any more
    bool retired() const { return retiredAt_.has_value(); }
    bool removed() const { return removed_; }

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
    double paceIn(const Weather& weather) const;
    double tyreGrip() const;
    double damagedGrip() const;
    double coldPace() const;

    DrivenCar& car_;
    const Circuit& circuit_;
    DriverProfile profile_;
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
    /// Metres right of the centreline, off the start
    std::optional<double> startLane_;
    double aside_ = 0.0;
    std::optional<TyreCall> tyres_;
    /// The last step's downforce behind other cars, of its own
    double wakeShare_ = 1.0;
    std::uint64_t wallHits_ = 0;
    double stuck_ = 0.0;
    std::optional<double> retiredAt_;
    bool removed_ = false;
    Tally tally_;
};

/// All of them on one circuit, among whom the player may be
class DriverField {
public:
    explicit DriverField(const Track& track);

    /// Before `start`
    ComputerDriver& add(DrivenCar& car, const DriverProfile& profile, double skill = kUsualSkill);
    /// Everyone is where they start from
    /// @param standing for a start from the grid; otherwise they are on their way
    /// @param weather for all, or none: dry
    void start(std::uint32_t seed, bool standing, DamageLevel damage = DamageLevel::Reduced,
               Weather* weather = nullptr);
    /// One step for all of them. After the player's, if there is one, and after the weather went on
    /// @param player nullptr without one. Feels the air behind the others from its next step on, and their
    /// touch at once
    void drive(double seconds, Weather* weather = nullptr, DrivenCar* player = nullptr);

    const std::vector<std::unique_ptr<ComputerDriver>>& drivers() const { return drivers_; }
    /// Seconds since the start
    double now() const { return now_; }

private:
    /// Nobody is beside the car, or comes up behind it
    bool clearBehind(const DrivenCar& car) const;

    ComputerDriver::Circuit circuit_;
    std::vector<std::unique_ptr<ComputerDriver>> drivers_;
    CarsTogether together_;
    /// The player's first; nullptr for one that isn't there
    std::vector<DrivenCar*> cars_;
    double now_ = 0.0;
    int races_ = 0;
};

} // namespace lcd
