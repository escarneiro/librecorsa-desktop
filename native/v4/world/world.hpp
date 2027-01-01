#pragma once

#include "v4/body_outline.hpp"
#include "v4/car_state.hpp"
#include "v4/car_v4.hpp"
#include "v4/road.hpp"
#include "v4/spawn.hpp"
#include "v4/world/circuit.hpp"
#include "v4/world/control.hpp"
#include "v4/world/damage.hpp"
#include "v4/world/driver_aids.hpp"
#include "v4/world/energy_rules.hpp"
#include "v4/world/fuel.hpp"
#include "v4/world/ggv_tables.hpp"
#include "v4/world/obb.hpp"
#include "v4/world/session.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd {
class Ground;
}

// A race's cars stepped together at 500 Hz on V4 (lc-ai's `world.rs`): up to twenty car slots, each fixed
// step in its phases. Before the cars: every car's place along the lap and the wakes' trails. Then each car
// alone, reading only its own slot and what is shared (ground, barriers, the road's rubber, the others'
// trails). Then contact, in the pairs' order, each car's knock and damage, then every car's barrier damage.
// Last, the road: rubber, marbles and heat where each car went. A step gives the same numbers in whatever
// order the cars of its second phase are taken.
//
// A car without those hands goes through its place's driver layer where one is set (`setDriverAidsJson`):
// the player's steering assist, rim, TC and ABS.
//
// Every car but the grid's first has a computer driver's hands (`AiCarControl`): a knock takes the pedals and
// the wheel from what drives it for a reaction time, a spin puts both feet in. Not here yet: the computer's
// plans and drivers (14.8.4, 14.8.5: until then a controlled car drives on its given inputs), the pit lane,
// snapshots and the other players' cars (14.8.6), the lap clock and the circuit as the computer reads it (the
// AI track, 14.8.4): without it a car's place along the lap is the distance it has driven.
namespace lcd::v4 {

inline constexpr std::size_t kMaxGridCars = 20;
/// The road's temperature (°C) when a world starts its road's evolution on its own
inline constexpr double kDefaultTrackTempC = 30.0;
inline constexpr std::size_t kIncidentRing = 64;
/// A computer's car this damaged is out of the race
inline constexpr double kWreckedOverall = 0.85;
/// A computer driver's skill until it is told one (`AiDriverConfig`'s default)
inline constexpr double kDefaultAiSkill = 0.97;
/// A car this far below where it last touched the ground has fallen through the world (m)
inline constexpr double kLostBelowTrackM = 15.0;
/// Steps two cars must be apart before their next touch is a new episode (1 s)
inline constexpr std::uint64_t kEpisodeClearSteps = 500;
/// Steps between a pair's impacts the cars feel within one episode (16 ms)
inline constexpr std::uint64_t kContactFeelSteps = 8;
/// A barrier touch slower than this doesn't count towards a car's time on it (m/s)
inline constexpr double kWallContactMinSpeedMs = 2.0;

/// Where a car is on the road: the road's heading (three.js yaw), its direction, its curvature (+ right), the
/// car's distance along it and offset across it (+ right), and the racing line's offset there
struct RoadFrame {
    double headingRad = 0.0;
    std::array<double, 2> tangent{0.0, 0.0};
    double curvature = 0.0;
    double sM = 0.0;
    double lateralM = 0.0;
    double racingLineLatM = 0.0;
    std::optional<double> lineCurvature;
};

/// A car's four wheels along the lap and across it, in the road's order: FR, FL, RR, RL
struct WheelsOnRoad {
    std::array<double, 4> s{};
    std::array<double, 4> lat{};
};

/// `projectWheelsToTrackSLat` (lc-track's `evolution.rs`): a car's four wheels (FR, FL, RR, RL, world x and
/// z) in the road's frame about the car; a wheel with no good place falls back to the wheelbase and half
/// track
void projectWheelsToTrackSLat(double carS, double carLat, double trackLengthM, std::array<double, 2> carPos,
                              std::array<double, 2> tangent, std::array<double, 2> binormal,
                              const std::array<std::optional<std::array<double, 2>>, 4>& wheels,
                              double wheelbaseM, double fallbackHalfTrackM, std::array<double, 4>& outS,
                              std::array<double, 4>& outLat);

/// A contact between two cars: the slots (a < b), the step, the closing speed, car a's place along the lap
struct ContactIncident {
    std::uint64_t step = 0;
    std::uint8_t a = 0;
    std::uint8_t b = 0;
    double impactMs = 0.0;
    double sM = 0.0;
};

/// Each wheel's track limits since they were last read
struct TrackLimitLatch {
    /// Bits 0 to 3 (FL, FR, RL, RR): that wheel wholly off the track on some step
    std::uint8_t wheelOffMask = 0;
    /// All four off at once, outside the pit lane
    bool allFourOff = false;
    std::array<float, 4> wheelOffM{};
};

/// One car of the grid
struct CarSlot {
    CarSlot(VehiclePhysics v, const std::string& code, bool ai, DamageLevel level);

    std::string code() const;
    bool dry() const { return burnsFuel && vehicle.fuelMassKg() <= 0.0; }
    /// The wake the car meets, the damage's share kept on top
    void setWake(std::optional<AeroWakeState> w);
    /// A pit stop's repair: the damage and its effects off
    void repair();
    /// What the car is doing, for its computer driver's hands
    AiControlCarState controlState() const;

    VehiclePhysics vehicle;
    ContactBox contactBox;
    CarDamage damage;
    /// A computer driver's hands when the car stops doing what it is asked (every car but the grid's first)
    std::optional<AiCarControl> control;
    /// The player's driver layer, when its place has one switched on
    std::optional<DriverAids> aids;
    /// The player's steering devices (none: the inputs' steer as an analog device)
    std::optional<DriverDevices> devices;
    /// On the computer's lighter levers (two 1 kHz substeps) unless the world runs every car in full
    bool aiLite = false;
    std::array<char, 4> carCode{};
    bool retired = false;
    /// The pit limiter holds the car at the lane's limit
    bool pitLimiter = false;
    bool contact = false;
    std::uint32_t contactSteps = 0;
    std::optional<AeroWakeState> wake;
    RoadFrame road;
    /// No car is coming up on this stretch (with no AI track, always)
    bool clearBehind = true;
    double lastSteer = 0.0;
    std::uint8_t carIndex = 0;
    std::uint32_t vehicleCode = 0;
    /// Distance driven since the spawn (m)
    double odometerM = 0.0;
    std::uint32_t recoveries = 0;
    /// s against a barrier faster than `kWallContactMinSpeedMs` since the spawn
    double wallContactS = 0.0;
    FuelFlow fuelFlow;
    bool burnsFuel = false;
    EnergyRules energy;
    TrackLimitLatch trackLimits;
    std::optional<SlotGarage> garage;

    // The world's own
    struct WallHit {
        double speedMs;
        double localX;
        double localZ;
    };
    std::optional<WallHit> wallHit;
    TrackEvolutionSample evolution;
    WheelsOnRoad wheelsAt;
    /// The last sane place on the ground: x, y, z, forward x, forward z
    std::array<double, 5> sanePose{};

private:
    friend class World;
    void applyDamageEffects(const CarDamageEffects& e);
    bool recoverIfLost(const VehicleEnv& env);
    void observeTrackLimits(Ground& ground);
};

/// The sky over the circuit, for the road's heat
struct Sky {
    double solarWm2 = 0.0;
    double cloud = 1.0;
    double humidity = 0.6;
    double airC = 20.0;
};

class World {
public:
    World(std::shared_ptr<Ground> ground, std::shared_ptr<const WallQuery> walls);

    /// Registers (or replaces) the car `vehicleCode` names: a bare config, or the envelope `{config, garage,
    /// fuel, carId, tyreConstruction}`. Throws `std::runtime_error` for what isn't one; the car before stays
    void registerCarJson(std::uint32_t vehicleCode, const std::string& json);
    /// A car of `vehicleCode` at grid place `carIdx` (0 the player's; the others on the lighter levers unless
    /// `allFull2kHz`), settled on the ground at (x, z), with the place's setup and session. A car there is
    /// replaced. Throws `std::runtime_error` for a bad place, pose or car
    void spawnCar(std::size_t carIdx, std::uint32_t vehicleCode, double x, double y, double z, double yawRad,
                  double speedMs);
    /// The setup (`LCS4`) of grid place `carIdx`, onto its car now and any later
    void loadSetup(std::size_t carIdx, std::span<const std::uint8_t> bytes);

    std::span<CarSlot> cars() { return slots_; }
    std::span<const CarSlot> cars() const { return slots_; }
    std::uint64_t steps() const { return steps_; }
    std::uint64_t incidentCount() const { return incidentCount_; }
    /// The incidents still in the ring, oldest first
    std::vector<ContactIncident> incidents() const;

    /// One 500 Hz step; `inputs[i]` drives slot `i`
    void step(std::span<const VehicleInputs> inputs);
    /// A race's start: every car repaired, its dice seeded from the field's seed and the race's count
    void startRace(std::uint32_t fieldSeed, std::uint32_t raceCount);

    /// The road's rubber, marbles and, on V4, its asphalt's heat from now on over a lap of `trackLengthM`
    void initTrackEvolution(double trackLengthM, double baseTrackTempC);
    void setTrackSurfaceJson(const std::string& json);
    void holdFullGrip(bool on);
    void resetTrackEvolution();
    const std::optional<Road>& road() const { return road_; }
    std::optional<Road>& road() { return road_; }

    void setWind(double windXMs, double windZMs);
    void setSky(double solarWm2, double cloud, double humidity, double airC);
    void setAirDensity(double rho);
    void setWaterMm(double mm);
    double waterMm() const { return waterMm_; }
    void loadCircuitJson(const std::string& json);
    const CircuitRules* circuit() const { return circuit_.get(); }

    void setFuelUse(std::size_t carIdx, bool on);
    /// A race's fuel (`needKg`, over the setup's own change when `own`), or none: the setup's again
    void setRaceFuel(std::size_t carIdx, std::optional<std::pair<double, bool>> load);
    /// A field car's fuel (kg), and whether it burns
    void setCarFuel(std::size_t carIdx, double kg, bool burns);
    void setSimRealismJson(const std::string& json);
    void setOvertakingRules(std::size_t carIdx, const std::string& rules);
    void setWeatherJson(std::size_t carIdx, const std::string& json);
    void setTyresJson(std::size_t carIdx, const std::string& json);
    void setAeroJson(std::size_t carIdx, const std::string& json);
    void setRaceSessionJson(std::size_t carIdx, const std::string& json);
    void setRaceControlJson(std::size_t carIdx, const std::string& json);
    void setEnergyButtons(std::size_t carIdx, EnergyButtons buttons);
    void setLiveControlsJson(std::size_t carIdx, const std::string& json);
    /// The place's driver layer (`DriverAidsConfig::fromJson`), its car's from rest; one switched off takes
    /// it away. A bad JSON throws and leaves the layer before
    void setDriverAidsJson(std::size_t carIdx, const std::string& json);
    /// The steering devices of the place's next steps, for its driver layer
    void setDriverDevices(std::size_t carIdx, const DriverDevices& devices);
    void setDamageLevel(std::size_t carIdx, const std::string& level);
    /// `car_limits_json`: the g-g-v table a car without a model's own plans on, given (`{speedsMs, latG,
    /// brakeG, accelG}`) or, from `{}`, measured on its own V4 physics on flat ground; the table as JSON.
    /// Throws `std::runtime_error` for a car not registered, one with a model's table, or a bad table
    std::string carLimitsJson(std::uint32_t vehicleCode, const std::string& json);
    /// The table the world keeps for `vehicleCode`, and how many it had made when it was (none without one)
    std::optional<std::pair<std::shared_ptr<const OwnGgvTable>, std::uint64_t>>
    ownLimits(std::uint32_t vehicleCode) const;
    void setEngineWear(std::size_t carIdx, bool on);

    const LagrangianWakeTrail* wakeTrail(std::size_t i) const;

    /// Water on the road for the rubber's sample (0 to 1), and how much the wet costs
    double wetness = 0.0;
    double wetSeverity = 1.0;
    /// Every car on four 2 kHz substeps
    bool allFull2kHz = false;

private:
    struct PairTouch {
        std::uint64_t last = 0;
        std::uint64_t felt = 0;
        bool logged = false;
        /// Whether to log a touch at `step`, and whether the cars feel it
        std::pair<bool, bool> touch(std::uint64_t step, double impactMs);
    };
    struct Registered {
        std::uint32_t code;
        RegisteredCar car;
        FuelFlow fuel;
    };

    struct OwnLimits {
        std::uint32_t code;
        std::uint64_t measured;
        std::shared_ptr<const OwnGgvTable> table;
    };
    /// What a car of `code` does at `v`, on flat ground: settled there, its pedals holding the speed
    std::pair<std::unique_ptr<World>, std::array<double, 2>> settled(std::uint32_t code, double v) const;
    double lateralG(std::uint32_t code, double v) const;
    double straightG(std::uint32_t code, double v, bool brake) const;
    std::array<std::vector<double>, 4> measureLimits(std::uint32_t code) const;

    CarSlot* slotAt(std::size_t idx);
    bool roadIsEven() const;
    void placeCarsByOdometer();
    void stepWakes();
    void stepCars(std::span<const VehicleInputs> inputs);
    void stepAlone(CarSlot& slot, const VehicleInputs& input, const VehicleEnv& env, double pitLimitMs);
    void resolveContacts();
    void observeDamage();
    void evolveTrack();

    std::shared_ptr<Ground> ground_;
    std::shared_ptr<const WallQuery> walls_;
    std::vector<CarSlot> slots_;
    std::optional<Road> road_;
    std::uint64_t steps_ = 0;
    std::array<ContactIncident, kIncidentRing> incidents_{};
    std::uint64_t incidentCount_ = 0;
    std::vector<Registered> registered_;
    std::array<std::optional<ChassisSetup>, kMaxGridCars> setups_{};
    double waterMm_ = 0.0;
    std::optional<double> airDensity_;
    std::vector<LagrangianWakeTrail> wakeTrails_ = std::vector<LagrangianWakeTrail>(kMaxGridCars);
    std::array<double, 2> windXz_{0.0, 0.0};
    std::optional<Sky> sky_;
    std::optional<TrackSurface> trackSurface_;
    bool fullGripHeld_ = false;
    std::shared_ptr<const CircuitRules> circuit_;
    std::array<OvertakingRules, kMaxGridCars> overtaking_{};
    std::array<bool, kMaxGridCars> fuelUse_{};
    SimRealismFlags realism_ = kFullRealism;
    std::array<std::optional<WeatherSample>, kMaxGridCars> weather_{};
    std::array<TyreChoice, kMaxGridCars> tyres_{};
    std::array<AeroChoice, kMaxGridCars> aero_{};
    std::array<RaceSession, kMaxGridCars> race_{};
    std::array<RaceControl, kMaxGridCars> raceControl_{};
    std::array<DamageLevel, kMaxGridCars> damageLevels_;
    std::array<bool, kMaxGridCars> engineWear_{};
    std::array<LiveControls, kMaxGridCars> live_{};
    std::array<std::optional<DriverAidsConfig>, kMaxGridCars> driverAids_{};
    std::vector<OwnLimits> ownLimits_;
    std::uint64_t ownLimitsMeasured_ = 0;
    std::vector<PairTouch> pairTouch_ = std::vector<PairTouch>(kMaxGridCars * kMaxGridCars);
};

/// lc-ai's `ai_abs` on V4: each wheel's brake share from a PI on its slip against a share of the tyre's peak,
/// `state` carried from step to step (1 at the start)
std::array<double, 4> aiAbsV4(std::array<double, 4>& state, const std::array<WheelState, 4>& wheels,
                              double speed, double dt);

/// The wake V4's trails leave for a car's aero
AeroWakeState v4AeroWake(const WakeSampleV4& w);
/// A car's sliding power (W): what it lays and warms the road with
double slidingPowerW(const VehiclePhysics& v);

} // namespace lcd::v4
