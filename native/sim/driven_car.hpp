#pragma once

#include "sim/autopilot.hpp"
#include "sim/car_contact.hpp"
#include "sim/car_wake.hpp"
#include "sim/driver_aids.hpp"
#include "sim/lap_timer.hpp"
#include "sim/live_guide.hpp"
#include "sim/overtake.hpp"
#include "sim/own_pace.hpp"
#include "sim/pit_lane.hpp"
#include "sim/race_fuel.hpp"
#include "sim/race_start.hpp"
#include "sim/racecraft.hpp"
#include "sim/steering_assist.hpp"
#include "sim/track_ground.hpp"
#include "sim/vehicle.hpp"
#include "sim/weather.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lcd {

/// What the player does now. Gear changes are made once for each time they are given.
struct PlayerInput {
    // Pedals, from 0 to 1
    double throttle = 0.0;
    double brake = 0.0;
    double clutch = 0.0;
    double handbrake = 0.0;
    /// A steering wheel, mouse or touch: from -1, full lock to the left, to 1. It turns the wheels itself.
    std::optional<double> steer;
    /// `steer` is the place of a real steering wheel. Otherwise the car's turns no faster than hands can.
    bool steeringWheel = false;
    /// A stick, from -1 to 1, which steers through the steering assist
    std::optional<double> stick;
    /// The steering keys: -1 left, 1 right, 0 none held. They steer through the assist. Nothing without a
    /// keyboard.
    std::optional<double> keys;
    /// Without a pedal for it the clutch works by itself
    bool hasClutch = true;

    bool shiftUp = false;
    bool shiftDown = false;
    bool neutral = false;
    /// First gear (1) or reverse (-1); 0 for none
    int select = 0;
    /// Opens the wings' flaps, or shuts them: pressed in this frame
    bool flaps = false;
    /// The motor gives all it has, while held
    bool push = false;
    /// The overtake mode of 2026, in a race: on, or off again. Pressed in this frame
    bool overtake = false;
};

/// Where the car is on the circuit, and how it moves there
struct CarPlace {
    /// Metres along the lap, and right of the centreline
    double s = 0.0;
    double lateral = 0.0;
    // m/s, forwards and to the left
    double forwards = 0.0;
    double sideways = 0.0;
    /// rad/s, positive to the right
    double turning = 0.0;
    /// On the ground, under the centre of mass
    Vector3 position;
    /// All four wheels are outside the track limits
    bool offTrack = false;
    /// In the pit lane, where `s` is the lane's
    std::optional<PitSpot> pit;
    /// How far the rear wheels have rolled (rad)
    double rolled = 0.0;
};

/// Pedals at a speed limit: the throttle eases off towards it, and faster than it the car is braked gently
struct LimitedPedals {
    double throttle = 0.0;
    double brake = 0.0;
};
/// @param speed, limit in m/s
LimitedPedals limitedPedals(double speed, double limit, double throttle, double brake);

/// The tyre setup a car comes with, as its setup sheet states it (a new `DrivenCar`'s `tyres()`, on that compound)
TyreSetup ownTyreSetup(const CarData& car, CompoundSlot compound = CompoundSlot::Soft);
/// The dials as they stand with these aids and this setup (`DrivenCar::tuner`); with a new `VehicleSetup`, the car's own
GarageTuner tunerOf(const CarData& car, const AidLevels& aids, const VehicleSetup& setup);
/// The dials set on these aids and this setup (`DrivenCar::setTuner`): one missing or not a number stays as
/// it is
/// @param onPro the player drives on the Pro preset: traction control and ABS stay off on a car that raced
/// without
void tune(const CarData& car, AidLevels& aids, VehicleSetup& setup, const GarageTuner& dials,
          bool onPro = false);

/// A car on a circuit with its driver: the player with the aids, or the autopilot; and the lap it drives (the
/// web's `F12026CarSim.ts`). For any frame time, it moves in steps of `kVehicleStep`.
class DrivenCar {
public:
    /// On the first place of the grid
    /// @param track has to live as long
    /// @param ground what it drives on, the circuit's model (`MeshGround`); without one, the ground its samples
    /// describe. Has to live as long.
    /// @param walls the circuit's model's barriers, met only on its ground (as the web's `attachColliders`); has
    /// to live as long
    /// @param edges those of another car on the same ground (`edges()`), or it looks for its own, which takes a while
    DrivenCar(const CarData& car, const Track& track, Ground* ground = nullptr, const Walls* walls = nullptr,
              std::shared_ptr<const AutopilotEdges> edges = nullptr);
    DrivenCar(const DrivenCar&) = delete;
    DrivenCar& operator=(const DrivenCar&) = delete;

    /// Puts the car on the grid with new tyres and a full start load of fuel
    /// @param race the car comes warm from a formation lap, and the lap times start anew
    void toGrid(std::size_t slot = 0, bool race = false);
    /// The same, but already moving before the lap's last corners; at rest on a hill climb's start, which has no
    /// flying lap
    void toFlyingStart();
    /// In a race's rolling start, behind the others, at the one speed for all of them. On a hill climb's
    /// start as `toGrid`
    void toRollingStart(std::size_t slot, std::size_t cars);
    /// Puts it elsewhere on the circuit, which spoils the lap
    void toPlace(double s, double speed = 0.0, double lateral = 0.0, bool keepTyres = false);

    /// At a standstill in a pit box, on the tyres it has. Spoils the lap. Nothing without a pit lane
    void toPitBox(std::size_t box);
    /// The same on the lane itself, or on the lap this far before the lane leaves it. For trials
    /// @param laneM along the lane (m), negative before it
    void toPitLane(double laneM);
    /// Moved down the lane along a path, with no forces: here now. Nothing without a pit lane
    /// @param laneM, offset the same place against the lane, as `PitSpot`
    void carryInPits(GroundPoint where, double heading, double speed, double laneM, double offset);
    /// Back on the road there, and driving
    void leavePits(GroundPoint where, double heading, double speed);
    /// Forwards (m/s), or how fast it is carried through the pits
    double pace() const { return carried_.value_or(place_.forwards); }
    /// At a standstill at the back of the grid, on the tyres it has. Spoils the lap
    void toBackOfGrid();
    /// As it was at an earlier moment, on the tyres and with the fuel it has now
    struct Before {
        GroundPoint where;
        double heading = 0.0;
        /// Along the lap (m), if it is known
        std::optional<double> s{};
        double speed = 0.0;
        bool inPits = false;
        // Of the lap, if they are known
        std::optional<int> lap{};
        std::optional<bool> outLap{};
    };
    /// Drives on from there. Spoils the lap
    void goBackTo(const Before& then);
    /// The circuit's, if it has one
    const PitLane* pitLane() const { return pitLane_ ? &*pitLane_ : nullptr; }

    /// kg in the tank
    void refuel(double mass);
    /// A race's fuel goes in now, and is burnt until the car's next start
    void setRaceFuel(const RaceFuel& race);
    /// What a lap of a race takes at most, driven by a copy of the car as it comes: some hundredths of a second's
    /// work, more for a very long lap
    std::optional<FuelLap> fuelLap() const;
    /// A new one of the kind on the same circuit, as it comes
    DrivenCar another() const;
    /// Driven by another physics from now on, at rest on the grid. Nothing without one
    void usePhysics(std::unique_ptr<OtherPhysics> physics);
    /// Its engine needs it
    bool ranDry() const { return burns() && !(fuel_ > 0.0); }
    /// As much as its engine burns in this time, moved along its line (`driveFuelLap`)
    void burnOnRails(double throttle, double seconds);

    /// The garage's changes to the car, put on it now (the web's `applyChassisSetup`): springs, bars, dampers, ride
    /// heights and the rest. A new fuel load goes in the tank now and at every start; other changes leave the fuel
    /// burnt so far. Blankets count from the next start.
    void setChassis(const ChassisSetup& setup);
    const ChassisSetup& chassis() const { return chassis_; }
    /// The wings' package, on top of which the setup's clicks go
    void setAeroPackage(AeroPackage package);
    AeroPackage aeroPackage() const { return aeroPackage_; }
    /// New tyres of that compound (the web's `tireCompound`). The pressures stay as far from the compound's own as
    /// they were from the last one's.
    void fitCompound(CompoundSlot compound);
    CompoundSlot compound() const { return compound_; }
    /// Cold pressures and camber, kept in the car's ranges (the web's `setTyreSetup`); one that isn't a number stays
    /// as it was
    void setTyres(const TyreSetup& setup);
    /// As the setup sheet states them (the web's `getTyreSetup`)
    TyreSetup tyres() const;
    /// The electronics' dials, as the web's `setLiveTuner` turns them: the aids' levels, the brakes' front share and
    /// migration, the engine map. Those the car has no dial for (slip angle TC, the cockpit's differential, a
    /// hybrid's kW) and any that isn't a number are left as they are.
    void setTuner(const GarageTuner& dials);
    /// Where they stand (the web's `getLiveTunerState`), those the car has
    GarageTuner tuner() const;

    /// The hour and the weather, from now on. They go on with the drive, and make the air, the wind and the
    /// road under each wheel (the web's `TrackEnvironment`). Tyres already on
    /// the car keep their heat. Without them it is dry and still, and as warm as at the golden hour.
    void setWeather(const Weather& weather);
    const std::optional<Weather>& weather() const { return weather_; }
    /// For other cars on the circuit, which sweep its road and feel it too
    std::optional<Weather>& weather() { return weather_; }
    /// The weather of now around the car, which has none of its own: another looks after it
    void feel(const Weather& weather);
    /// Its tyres lay rubber on the road, before it feels the weather there
    void layRubber(Weather& weather, double seconds) const;
    /// The same, once its tyres have swept some water off the road and laid their rubber
    void dry(Weather& weather, double seconds);

    /// The air behind other cars that it drives in, from its next step on
    void setWake(const Wake& wake);
    /// For cars that touch: its box, and how it moves
    const ContactBox& contactBox() const { return contactBox_; }
    ContactBody contactBody() const;
    /// Another car did this to it
    void shove(const Shove& by);

    /// Where the road ends for its autopilot, on a circuit's model only
    const std::shared_ptr<const AutopilotEdges>& edges() const { return edges_; }

    /// Drives on by some seconds, at most a quarter of one
    void drive(double seconds, const PlayerInput& input);

    const Vehicle& vehicle() const { return vehicle_; }
    /// For its setup, damage and surroundings
    Vehicle& vehicle() { return vehicle_; }
    const CarPlace& place() const { return place_; }
    const LapTimes& times() const { return timer_.times(); }
    const DriverAids& electronics() const { return electronics_; }
    Autopilot& autopilot() { return autopilot_; }
    /// The pedals the player last gave, throttle and brake, before the aids, the limiter or the grid hold
    /// them; the autopilot's while it drives
    std::array<double, 2> pedals() const { return pedals_; }
    /// Lost under the road in the last frame and put back on it, which ended that frame's drive
    bool lostNow() const { return lostNow_; }
    const Autopilot& autopilot() const { return autopilot_; }
    /// Gained forwards in its last step (m/s²)
    double gaining() const { return along_; }
    /// DriveState::chassisG
    double chassisG() const { return chassisG_; }
    /// The driver's last, from -1 to 1
    double steering() const { return steering_; }
    /// Of keys and sticks
    SteeringAssist& steeringAssist() { return assist_; }
    const SteeringAssist& steeringAssist() const { return assist_; }
    double fuel() const { return fuel_; }
    /// What the braking guide shown to the player follows: the tyres' heat, pressure, wear and damage, the
    /// rubber under them, and the water on the racing line
    GuideReading guideReading() const;
    /// Barrier impacts since the car was made: one more with each
    std::uint64_t wallImpacts() const { return wallImpacts_; }
    /// Those at 6 m/s or more into the barrier (the web's `wallHardHits`), since the car was last put
    /// somewhere
    std::uint64_t hardWallHits() const { return hardWallHits_; }
    /// The newest of them all, forgotten when the car is put somewhere: a hit that nobody has read by then
    /// counts for nothing
    const std::optional<WallImpact>& lastImpact() const { return lastImpact_; }
    /// Seconds that it has touched barriers while moving, since it was put down
    double wallContact() const { return wallContact_; }
    /// The driver's choice, on a car with `FormulaEnergy`
    void setEnergyMode(EnergyMode mode) { energyMode_ = vehicle_.setup.energyMode = mode; }
    EnergyMode energyMode() const { return energyMode_; }
    /// The motor gives all it has for some seconds, and then not for some others (the web's
    /// `activateBoostOverride`)
    /// @return whether it does
    bool startBoost();
    double boostLeft() const { return boost_; }
    /// It does now
    bool pushes() const { return pushes_; }
    const OvertakeMode& overtakeMode() const { return overtake_; }
    /// It is on by the driver's choice; or by itself (`automaticOvertake`)
    bool overtakes() const { return overtakes_; }
    bool overtakesByItself() const { return overtakesByItself_; }
    /// Of a 2026 car: the driver, or the autopilot, asks for all that the battery gives
    bool boosts() const { return vehicle_.energy.boosts; }
    /// Race control calls the road slippery: 2026's flaps and overtake mode stay as they are then
    bool lowGrip() const { return vehicle_.flapRules.lowGrip; }
    /// What a car with flaps was told last
    struct FlapWord {
        enum class Kind {
            /// It passed a zone's detection point: whether its flaps may open there
            Zone,
            /// 2026: a stretch where they may open is ahead
            Straight,
            /// 2026, in a race: whether it has earned the overtake mode
            Overtake
        };
        Kind kind = Kind::Zone;
        std::string zone{};
        bool earned = false;
        /// Another one each time
        std::uint64_t count = 0;

        bool operator==(const FlapWord&) const = default;
    };
    const std::optional<FlapWord>& flapWord() const { return flapWord_; }
    /// This lap doesn't count
    void spoilLap() { timer_.spoil(); }

    // May change at any time
    /// Of the player's aids. At first the car's `semiPro`
    AidLevels aids;
    /// The player is on the Pro preset (`tune`)
    bool onPro = false;
    bool autopilotDrives = false;
    /// The autopilot puts itself back on the road after standing still for some seconds. Not for a computer driver in a
    /// race, whom the marshals look after
    bool autopilotRecovers = true;
    /// And changes down where it leaves a slow corner in too high a gear (`Vehicle::kickdown`)
    bool autopilotKicksDown = false;
    bool automaticGearbox = true;
    bool automaticClutch = true;
    /// A car that is placed at rest waits out of gear
    bool restsInNeutral = false;
    /// Also outside of a race with fuel. Off in every one of the web's modes
    bool burnsFuel = false;
    /// Cars without tyre blankets leave the garage cold
    bool coldStarts = true;
    /// The stick steers through the steering assist. Without it, it turns the wheels itself.
    bool stickAssist = true;
    /// A speed limiter that is on, and its speed (m/s): it eases the throttle, brakes and cuts the ignition. Not
    /// for the autopilot
    std::optional<double> limiter;
    /// Held on the grid under the lights with its engine running, until its driver lets the clutch out
    /// (`GridHold`). The autopilot waits
    bool heldOnGrid = false;

    /// What race control says of its flaps and its overtake mode
    RaceAids raceAids;
    /// Flat out on a straight that is made for it, the overtake mode of 2026 comes on by itself, with less of
    /// its power
    bool automaticOvertake = true;
    /// A session of laps against time, for the energy rules of 2026
    bool againstTime = false;
    /// What the autopilot does with the battery in a race. None: as the driver has it
    std::optional<BatteryUse> batteryUse;

    /// Race control judges the car once it is back on the track (`TrackLimits`): being off costs no lap by
    /// itself
    bool judgedLater = false;
    /// And it hasn't decided yet: a lap that ends now doesn't count
    bool undecided = false;

    /// After each step of the vehicle, for recording
    std::function<void(const DriverInput&)> onStep;

private:
    /// A place of the road, as `CarPlace`
    struct RoadPlace {
        double s = 0.0;
        double lateral = 0.0;
    };
    RoadPlace wheelPlace(std::size_t wheel, const TrackSample& here) const;
    void putAt(double s, double lateral, double speed, bool keepTyres);
    void put(GroundPoint where, double heading, double s, double speed, bool keepTyres);
    /// @param inPits it stands in the pit lane
    void settle(bool inPits = false);
    /// The speeds that the car's own line allows at a place of the lap (m/s)
    double plainSpeedAt(double s);
    void followWetGuide(bool tyresChanged);
    /// A cold pressure at the tyres' temperature as the setup sheet states it, or back
    double sheetPressure(double pressure, bool toSheet) const;
    DriverInput playerInput(const PlayerInput& input, std::optional<double> direct);
    AssistedCar assisted(double brake) const;
    void stepOnce(DriverInput input);
    void burnFuel(double throttle);
    /// kg/s at full throttle, now
    double fuelFlow() const;
    void burn(double mass);
    bool burns() const { return burnsFuel || raceFuel_.has_value(); }
    std::size_t engineMap() const;
    /// The garage's load, for a start
    void fillUp();
    bool recoverIfLost();
    bool turnsGently() const;
    void recoverIfStuck(double seconds);
    /// The mode that the motor works in
    /// Tells the driver of the flaps and the overtake mode, if the car passed a place for it
    void tellOfFlaps(double from, double to);
    void choosePower(const PlayerInput& input, double seconds);
    /// Under the rules of 2026
    void chooseEnergy(const PlayerInput& input, double charge);
    void putBack(GroundPoint where, double heading, double s, double speed, bool inPits);
    void findPlace();
    /// The car against the pit lane, once `place_` is known
    void followPitLane(double roadWidth);
    bool outsideLimits();
    /// `outsideLimits`, but for a visit to the pits
    /// @param seconds since the last time
    bool judgeLimits(double seconds);
    bool onPitRoad() const;

    const Track& track_;
    TrackGround samplesGround_;
    /// What the car drives on and its limits are judged on
    Ground* ground_;
    Vehicle vehicle_;
    DriverAids electronics_;
    /// Where the road ends, on a circuit's model only
    std::shared_ptr<const AutopilotEdges> edges_;
    /// On the circuit's model only
    const Walls* walls_ = nullptr;
    // Worked out for the first flying start
    std::optional<OwnPace> pace_;
    std::vector<float> plainSpeeds_;
    Autopilot autopilot_;
    LapTimer timer_;
    CarPlace place_;
    std::optional<PitLane> pitLane_;
    std::optional<PitLaneTracker> pitTracker_;
    /// Just put down in the pit lane
    bool placedInPits_ = false;
    /// Moved down the pit lane by `carryInPits`
    /// How fast through the pits (m/s)
    std::optional<double> carried_;
    bool outside_ = false;
    /// It has been in the pit lane, and not back on the track yet: on the pit road it is on its way out
    bool pitVisit_ = false;
    /// Off the track on the way into the pits: no verdict until it is in the lane, or back on the track. Then the
    /// verdict stands for some seconds, and the lap's next one isn't put off
    bool entryHeld_ = false;
    bool entryJudged_ = false;
    double entryVerdict_ = 0.0;
    int judgedLap_ = 0;
    /// Where the car was, for finding it sooner
    std::optional<double> near_;
    /// The same for the vehicle, which looks in every step
    std::optional<double> nearInStep_;
    // Seconds: of the boost, and until the next may begin
    double boost_ = 0.0;
    double boostRests_ = 0.0;
    bool pushes_ = false;
    EnergyMode energyMode_ = EnergyMode::Race;
    OvertakeMode overtake_;
    /// `OvertakeMode::laps` when the driver last chose
    int overtakeLap_ = 0;
    bool overtakes_ = false;
    bool overtakesByItself_ = false;
    std::optional<FlapWord> flapWord_;
    std::uint64_t flapWords_ = 0;
    /// Shares of the lap where a 2026 car is told of each straight
    std::vector<double> straightsTold_;
    /// The autopilot's boost
    bool spends_ = false;
    bool lowGrip_ = false;
    /// The run-up to a lap against time began here (m)
    std::optional<double> runUpFrom_;
    /// The car as its data has it, without the garage's changes
    const CarData base_;
    ChassisSetup chassis_;
    AeroPackage aeroPackage_ = AeroPackage::Balanced;
    CompoundSlot compound_ = CompoundSlot::Soft;
    /// psi, at the tyres' own temperature for cold pressures: front left, front right, rear left, rear right
    std::array<double, 4> coldPressures_{};
    double fuel_ = 0.0;
    /// `CarData::fuelFlowForSpeed`
    std::optional<Curve> fuelForSpeed_;
    /// In a race that burns fuel
    std::optional<FuelLoad> raceFuel_;
    std::optional<Weather> weather_;
    Wake wake_;
    ContactBox contactBox_;
    WetGuideShare guideShare_;
    std::uint64_t wallImpacts_ = 0;
    std::uint64_t hardWallHits_ = 0;
    std::optional<WallImpact> lastImpact_;
    double wallContact_ = 0.0;
    double steering_ = 0.0;
    std::optional<double> lastWheel_;
    std::array<double, 2> pedals_{};
    bool lostNow_ = false;
    GridHold hold_;
    SteeringAssist assist_;
    // Of the last step (m/s²)
    double along_ = 0.0;
    double sideways_ = 0.0;
    double chassisG_ = 1.0;
    // Seconds
    double waiting_ = 0.0;
    double autopilotIdle_ = 0.0;
    double stuck_ = 0.0;
    /// Gear changes asked for that no step has made yet
    struct Shifts {
        bool up = false;
        bool down = false;
        bool neutral = false;
        int select = 0;
        bool flaps = false;
    };
    Shifts shifts_;
};

} // namespace lcd
