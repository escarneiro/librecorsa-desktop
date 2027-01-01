#pragma once

#include "core/quaternion.hpp"
#include "core/vector3.hpp"
#include "sim/aero_frame.hpp"
#include "sim/auto_gearbox.hpp"
#include "sim/brake_disc.hpp"
#include "sim/brake_pressure.hpp"
#include "sim/car_control.hpp"
#include "sim/car_data.hpp"
#include "sim/energy_circuit.hpp"
#include "sim/energy_control.hpp"
#include "sim/flaps.hpp"
#include "sim/ground.hpp"
#include "sim/kerb_hits.hpp"
#include "sim/other_physics.hpp"
#include "sim/road_texture.hpp"
#include "sim/stall.hpp"
#include "sim/suspension.hpp"
#include "sim/suspension_flex.hpp"
#include "sim/tyre.hpp"
#include "sim/tyre_load.hpp"
#include "sim/walls.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

/// A car driving (the web's `VehiclePhysics.ts`). Metres, kg, N, Nm, rad and seconds in the world's axes: y
/// is up, and the car's own are x to its left, y up and z forward. Wheels are front left, front right, rear
/// left, rear right.
namespace lcd {

/// Of simulated time, for each `Vehicle::step`
inline constexpr double kVehicleStep = 0.002;

struct DriverInput {
    // Pedals, from 0 to 1
    double throttle = 0.0;
    double brake = 0.0;
    double clutch = 0.0;
    double handbrake = 0.0;
    /// From -1, full lock to the left, to 1
    double steer = 0.0;
    /// The share of the engine's sparks that traction control leaves
    double ignition = 1.0;
    /// The share of each wheel's brake that the ABS leaves
    std::array<double, 4> brakes{1.0, 1.0, 1.0, 1.0};

    // The gearbox. Each does its work once, when it turns true, or to another gear
    bool shiftUp = false;
    bool shiftDown = false;
    bool neutral = false;
    /// First gear (1) or reverse (-1) from any other; 0 for none
    int select = 0;
    /// Opens the wings' flaps, or shuts them
    bool flaps = false;
};

/// Heat in one tyre (°C). The strips go from the inner one to the outer.
struct TyreHeat {
    Strips surface{};
    /// Of the outermost skin, over the surface's
    Strips flash{};
    Strips bulk{};
    Strips carcass{};
    // Means of the strips: by load, by load, and of the bulk and the carcass together
    double meanSurface = 0.0;
    double meanFlash = 0.0;
    double core = 0.0;
    double rim = 0.0;
    double gas = 0.0;
};

/// From 0, as new, to 1
struct TyreWear {
    Strips strips{};
    double mean = 0.0;
    /// Round the tread, in equal parts
    std::array<float, 16> around{};
    double flatSpot = 0.0;
    double graining = 0.0;
    double blistering = 0.0;
    double dirt = 0.0;
    /// Degree-seconds over the best temperatures
    Strips overheated{};
    // The grip left
    Strips wornGrip{1.0, 1.0, 1.0};
    Strips overheatedGrip{1.0, 1.0, 1.0};
};

struct VehicleWheel {
    bool front = false;
    bool left = false;
    /// Where the suspension holds the body, from its centre of mass
    Vector3 mount;
    /// From the wheel's centre up to there, at rest
    double restLength = 0.0;
    /// How far the car's weight presses the spring
    double preload = 0.0;

    Vector3 mountPlace;
    Vector3 mountSpeed;
    /// Under the tyre, when `grounded`
    GroundHit ground;
    bool grounded = false;
    /// The height the tyre stands on, which climbs a step in the road bit by bit. NaN in the air.
    double contactHeight = std::numeric_limits<double>::quiet_NaN();
    // Of the wheel's centre
    double hubHeight = 0.0;
    double hubSpeed = 0.0;

    /// Up from rest
    double travel = 0.0;
    double travelSpeed = 0.0;
    /// Of springs, dampers and bars together
    double springForce = 0.0;
    /// Until the bump stop
    double stopGap = 0.0;

    /// How far the road presses the tyre in
    double deflection = 0.0;
    double loadedRadius = 0.0;
    double rollingRadius = 0.0;
    double patchHalfLength = 0.0;
    /// N/m
    double tyreRate = 0.0;
    double load = 0.0;
    KerbHits kerb;
    // The road's force on the tyre, forwards and to the left of where the wheel points
    double forceAlong = 0.0;
    double forceSideways = 0.0;
    /// About the road's normal, and the same as the steering feels it
    double aligning = 0.0;
    double aligningAtRack = 0.0;
    /// From turning the wheel on the spot, and the same as the steering feels it
    double twisting = 0.0;
    double twistingAtRack = 0.0;
    double twist = 0.0;
    /// What the wheel steers by itself, without the driver. NaN before the first step.
    double ownSteer = std::numeric_limits<double>::quiet_NaN();
    /// About the wheel's direction
    double tipping = 0.0;
    /// On the steering, from the spinning wheel
    double gyro = 0.0;

    /// rad/s
    double spin = 0.0;
    double rotation = 0.0;
    /// Positive to the left
    double steer = 0.0;
    /// Inwards at the front, from the links and damage
    double toe = 0.0;
    /// Given way to the side force by the steering, and by the links
    double steeringFlex = 0.0;
    FlexedWheel flex;
    // As `WheelStance`'s
    double trail = 0.0;
    double scrub = 0.0;
    /// Positive with the top to the car's left
    double camber = 0.0;

    // Slip, which follows the wheel's movement with a lag
    double slipRatio = 0.0;
    double sideSlip = 0.0;
    double slipAngle = 0.0;
    /// Both together: 1 where the tyre gives the most force
    double slip = 0.0;
    // Where that is now
    double peakSlipAngle = 0.0;
    double peakBraking = 0.1;
    double peakDriving = 0.1;
    /// The share used of the most force
    double gripUsed = 0.0;
    double corneringStiffness = 0.0;
    double frictionY = 0.0;
    double frictionX = 0.0;
    /// Everything that isn't load, camber or slip
    double grip = 1.0;
    double heatGrip = 1.0;
    /// From heat, pressure and wear
    double conditionGrip = 1.0;
    // Of the contact patch over the ground
    double speedAlong = 0.0;
    double speedSideways = 0.0;
    /// The tread's over the ground, along the wheel
    double sliding = 0.0;

    Strips stripLoads{1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};
    TyreHeat heat;
    TyreWear wear;
    /// The radius missing at a flat spot
    double radiusLoss = 0.0;
    // psi
    double coldPressure = 0.0;
    double pressure = 0.0;

    BrakeDisc disc;
    /// From 0 to 1
    double brakeLine = 0.0;
    double discTorque = 0.0;
    /// With the handbrake and the tyre's rolling resistance
    double brakeTorque = 0.0;
    double driveTorque = 0.0;
};

/// The engine, gearbox and what is between them and the wheels
struct Drivetrain {
    /// 0 is neutral, -1 reverse
    int gear = 1;
    /// rad/s
    double engineSpeed = 0.0;
    /// The throttle plate as the engine's air follows it, from 0 to 1
    double plate = 0.0;
    /// The turbo's, as in `TurboData`, and those of `EngineData::moreTurbos`
    double boost = 0.0;
    std::vector<double> moreBoosts;
    /// 1 when closed
    double clutch = 1.0;
    /// 1 when the engine turns faster than the gearbox by its idle speed or more
    double clutchSlip = 0.0;
    /// The most that the differential holds the wheels together with
    double locking = 0.0;
    /// With four-wheel drive: what the coupling in the middle gives the other axle (Nm), and that one's `locking`
    double coupled = 0.0;
    double coupledLocking = 0.0;
    // Of the half shafts: their mean, and half of what they differ by
    double shaftTwist = 0.0;
    double shaftTwistDifference = 0.0;
    /// The front's share of the brakes now
    double brakeShare = 0.0;
    /// W, as means over the step
    double enginePower = 0.0;
    double shaftPower = 0.0;
    /// How much faster the engine got over the last part of a step (rad/s), on a car with a power cap
    double gained = 0.0;
    // Of a hybrid. The battery (J) keeps what it has when the car is put elsewhere
    double battery = 0.0;
    /// Nm at the crankshaft: below 0 it brakes, and charges the battery
    double motorTorque = 0.0;
    /// The motor drives alone, the engine off
    bool electric = false;
    /// The engine has started on this way through the pits
    bool startedInPits = false;
    /// How long it has gone steadily, and how fast it went (s, km/h)
    double steady = 0.0;
    double paceBefore = 0.0;
    /// What the engine and the motor gave before the traction control took its part (Nm)
    double engineUncut = 0.0;
    double motorUncut = 0.0;
    /// Of what is asked of the motor, what traction control leaves, without its chatter
    double motorShare = 1.0;
    // With `FormulaEnergy`. The first motor's in this lap, out of the battery and into it (J), which a
    // placement keeps
    double lapDriven = 0.0;
    double lapCharged = 0.0;
    /// What the motor on the turbo makes of the exhaust, or below 0 takes from the battery to spin it (W)
    double turboMotor = 0.0;
    /// It started from a standstill, and isn't fast enough yet for the motor to help
    bool startsOff = false;
    /// Under the rules of 2026
    EnergyControl control;
    /// The throttle with what the engine burns more, for the motor to charge the battery
    double chargingPlate = 0.0;
    /// The battery is full at the line, as after a whole lap
    bool fillsAtLine = false;
    /// °C, on a car whose radiator the garage opens. It stays when the car is put elsewhere on its tyres
    double coolant = 90.0;

    // Seconds left
    double shifting = 0.0;
    double limiting = 0.0;
    // And since then
    double sinceUp = std::numeric_limits<double>::infinity();
    double sinceDown = std::numeric_limits<double>::infinity();
    /// The way to shift when this shift is done, as `OwnShift::direction`
    int waiting = 0;
    OwnShift own;
    Stall stall;
};

/// Forces of the air
struct AirForces {
    /// Of the floor over the road, at the axles
    double frontHeight = 0.0;
    double rearHeight = 0.0;
    double downforce = 0.0;
    /// The front axle's part
    double frontDownforce = 0.0;
    /// And the rear's, on a car with a map
    double rearDownforce = 0.0;
    double drag = 0.0;
    /// Degrees that the air comes from the side
    double yaw = 0.0;
    // Coefficient times area (m²), following what the wings ask for with a lag
    bool lagging = false;
    std::vector<double> wings;
    double frontBody = 0.0;
    double rearBody = 0.0;
    double lateDrag = 0.0;
    /// Times the height it acts at, on a car whose wings have their own
    double lateDragMoment = 0.0;
};

/// What the front wheels do to the driver's hands, as shares of `ChassisData::fullTorque`, -1 to 1
struct SteeringPull {
    double now = 0.0;
    /// Over the last step
    double mean = 0.0;
    /// Over the settling of the car when it was last placed
    double settled = 0.0;
};

/// Of the car with barriers. Speeds are those into the barrier (m/s).
struct WallContact {
    bool now = false;
    /// The hardest of hits since it began to touch
    double hardest = 0.0;
    // Anywhere in the last step
    bool inStep = false;
    double hardestInStep = 0.0;
};

struct WallImpact {
    /// m/s
    double speed = 0.0;
    /// On the car, from its centre: x to its left, z forward
    GroundPoint place;
};

/// All that changes as the car drives. A copy of it is the car at one moment.
struct VehicleState {
    /// Of the centre of mass
    Vector3 position;
    Quaternion orientation;
    Vector3 velocity;
    /// rad/s
    Vector3 turning;
    /// The body between the axles
    double bodyTwist = 0.0;
    double bodyTwistSpeed = 0.0;
    std::array<VehicleWheel, 4> wheels;
    /// What has worn off the skid blocks at the plank's corners (mm), in the wheels' order
    std::array<double, 4> skidWear{};
    Drivetrain drive;
    AirForces air;
    Flaps flaps;
    /// Along the lap, as a share of it, if somebody looks (`Vehicle::findsLap`)
    double lapPlace = std::numeric_limits<double>::quiet_NaN();
    SteeringPull steering;
    WallContact walls;
    // Felt by the driver, in g: forwards and to the left
    double longitudinalG = 0.0;
    double lateralG = 0.0;
    // All on the body in the last part of the step
    Vector3 force;
    Vector3 torque;
    /// Those but for gravity, for each kg
    Vector3 push;
};

/// What the driver or the garage may change on a car
struct VehicleSetup {
    /// More height than the car's data has
    double rideHeight = 0.0;
    // Of each wheel, on top of what the links give
    double frontToe = 0.0;
    double rearToe = 0.0;
    /// Steps of `BrakeData::shareStep`
    double brakeShareSteps = 0.0;
    /// The front share's move under a hard pedal, as the driver dials it. Missing: the car's own
    std::optional<double> brakeMigration = std::nullopt;
    // 1 as usual
    double frontDucts = 1.0;
    double rearDucts = 1.0;
    // The garage's steps of the openings, for `AeroData::Cooling`
    double frontDuctSteps = 0.0;
    double rearDuctSteps = 0.0;
    double radiatorSteps = 0.0;
    double engineBraking = 1.0;
    /// The most boost that the wastegate lets the turbos make, as a share of theirs: 0.4 at the least
    double wastegate = 1.0;
    /// From 1 to 5, where the throttle gets softer and the engine weaker
    int engineMap = 1;
    /// A hybrid's dials (kW). Missing: where the car has them
    std::optional<double> motorDrive = std::nullopt;
    std::optional<double> motorCharge = std::nullopt;
    EnergyMode energyMode = EnergyMode::Race;
    /// The differential's dials, from 1 to 12: without throttle, or into a corner; in its middle; and with
    /// throttle, or out of it. Missing: as the car has them
    std::optional<double> coastLock = std::nullopt;
    std::optional<double> midLock = std::nullopt;
    std::optional<double> powerLock = std::nullopt;
    bool automaticClutch = true;
    bool automaticGearbox = true;
    /// Warm before the start. Missing: as the tyres' kind has it
    std::optional<bool> blankets = std::nullopt;
    /// Cars without blankets start with cold tyres and brakes
    bool coldStart = false;
    /// The front wheels' angle at full lock (rad), after the garage's steering ratio. Missing: the car's.
    std::optional<double> lock = std::nullopt;
};

/// Of a car under the energy rules of 2026
struct EnergyOrders {
    // Missing: on a road that nobody knows
    std::shared_ptr<const EnergyCircuit> circuit;
    std::shared_ptr<const BrakingAhead> braking;
    EnergySession session = EnergySession::Practice;
    bool boosts = false;
    bool overtakes = false;
    /// Of what overtaking adds
    double overtakeShare = 1.0;
    /// Race control's word on the road's grip
    bool lowGrip = false;
    /// What the battery may take more in this lap (J)
    double moreCharge = 0.0;
    /// The run-up to a lap against time began here (m): it starts that lap with a full battery
    std::optional<double> runUpFrom = std::nullopt;
};

/// How much of the physics counts. All of it is the usual.
struct Realism {
    double tyreWear = 1.0;
    /// Of what the tyres lose by heat
    double tyreHeat = 1.0;
    /// Of what they lose in the wet
    double wet = 1.0;
};

/// Factors on what a hit has spoiled
struct VehicleDamage {
    std::array<double, 4> grip{1.0, 1.0, 1.0, 1.0};
    /// rad, added
    std::array<double, 4> toe{};
    double power = 1.0;
    double drag = 1.0;
    double frontDownforce = 1.0;
    double rearDownforce = 1.0;
};

/// The air and the road
struct Surroundings {
    /// kg/m³
    double airDensity = 1.225;
    // °C
    double air = 27.0;
    double road = 41.0;
    /// m/s
    Vector3 wind;
    /// On the road (mm): under each wheel, or everywhere when those are all 0
    std::array<double, 4> waterUnder{};
    double water = 0.0;
    /// From 0 to 1, for a road that is damp without standing water
    double wetness = 0.0;
    // Of the rubber laid on the road, under each wheel: the grip, and the loose rubber, from 0 to 1
    std::array<double, 4> roadGrip{1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> marbles{};
    // Behind another car
    double wakeDrag = 1.0;
    double wakeFrontDownforce = 1.0;
    double wakeRearDownforce = 1.0;
    /// From 0 to 1
    double spray = 0.0;
};

/// Not ported yet: cars with only an electric drive (`car_file` refuses them)
class Vehicle {
public:
    /// @param ground has to live as long as the vehicle, or until `setGround`
    /// @param compound one of `car.compounds`
    Vehicle(CarData car, Ground& ground, std::size_t compound);

    /// Puts the car on the ground, at rest on its brakes or rolling, with its suspension settled. Takes the
    /// time of a second of driving or so.
    /// @param heading rad, 0 towards +z and positive to the left
    /// @param keepTyres with their heat and wear, and the brakes' heat
    void place(GroundPoint where, double heading, double speed = 0.0, bool keepTyres = false);
    /// Drives on by `kVehicleStep`
    void step(const DriverInput& input);
    /// Moved along a path from outside, with no forces: it keeps the height over the ground that it had when this
    /// began, and its wheels roll. Before it drives again, `endCarry` and `place`
    void carry(GroundPoint where, double heading, double speed);
    void endCarry() { carriedAt_.reset(); }
    /// Of the most worn strip of its tyres: 1 where the grip falls away
    double tyreWear() const;

    const CarData& car() const { return car_; }
    const VehicleState& state() const { return state_; }
    /// For tests and for what moves a car without driving it
    VehicleState& state() { return state_; }
    const Tyre& tyre(bool front) const { return tyres_[front ? 0 : 1]; }

    double mass() const { return mass_; }
    double fuel() const { return fuel_; }
    /// kg. Takes effect on the car's height when it is next placed.
    void setFuel(double mass);
    /// Fills a hybrid's battery
    void chargeBattery();
    /// New tyres
    void fitTyres(std::size_t compound);
    /// psi
    void setColdPressure(std::size_t wheel, double pressure);
    /// For the garage's changes to the car's data. What the vehicle worked out from the car when it was made
    /// (its tyres, curves, brake lags, outline and rake at rest) stays. `refit` after it.
    void changeCar(const CarData& car);
    /// All of the garage's setup, which `changeCar` and `setup` have already: only for another physics
    void setGarage(const ChassisSetup& chassis, AeroPackage package);
    /// Driven by another physics from now on. `place` it after this
    void usePhysics(std::unique_ptr<OtherPhysics> physics) { other_ = std::move(physics); }
    /// Driven by another physics than V3
    bool otherPhysics() const { return other_ != nullptr; }
    /// The front wheels' angle at full lock (rad)
    double lock() const { return setup.lock.value_or(lock_); }
    void setGround(Ground& ground) { ground_ = &ground; }
    Ground& ground() const { return *ground_; }
    /// Barriers, which have to live as long; none with nullptr
    void setWalls(const Walls* walls) { walls_ = walls; }
    const Walls* walls() const { return walls_; }
    void setRoughness(const RoadRoughness* roughness) { roughness_ = roughness; }
    /// It was placed after its last step
    bool placedSinceStep() const { return placed_; }
    /// A frame of the game begins: `frameSteering` is of its steps from now on (the web reads its mean at
    /// each frame's end, and as it places a car, which uses up the settling's)
    void startFrame() {
        frameSteeringSum_ = 0.0;
        frameSteeringParts_ = 0;
    }
    /// The steering's torque on the rim (the vehicle's sign, + to the left) over every part of every step
    /// since `startFrame`, as the web's `takeFfbAverage`; the latest part's before any
    double frameSteering() const {
        if (frameSteeringParts_ > 0)
            return frameSteeringSum_ / frameSteeringParts_;
        return state_.steering.now;
    }

    double speed() const { return length(state_.velocity); }
    /// What the last step was given, as it took it (pedals clamped): the web's `lastInputs`
    const DriverInput& lastInput() const { return lastInput_; }
    double engineRpm() const;
    /// The turbo's pressure on a gauge that shows 1 without boost (bar)
    double boostBar() const;
    /// A wheel's load, at rest on level ground
    double restingLoad(bool front) const;
    /// How much less it brakes in the tow of another car than without one (m/s²)
    double brakingLostToTow() const;
    /// No numbers that mean the physics has blown up
    bool isSane() const;

    // May change between steps. `refit` after changing the ride height.
    VehicleSetup setup;
    Realism realism;
    VehicleDamage damage;
    Surroundings surroundings;
    /// Tyres lose grip for good when overheated
    bool racing = false;
    /// The lighter physics of a computer driver's car (the web's `aiLitePhysics`), at about half the cost: two parts to
    /// a step, the ground looked for once every two steps (every one with a wheel in the air) and taken as flat in
    /// between, by its middle only for a tyre, and the tyres' heat worked out every fourth step. The car settles
    /// as any other.
    bool light = false;
    /// The gearbox goes down a gear out of a corner where that gives clearly more power, for a computer driver (the
    /// web's `aiKickdown`)
    bool kickdown = false;
    /// Where the flaps may open
    FlapRules flapRules;
    /// Finds its place along the lap, as a share of it. Without, the flaps open everywhere and a lap's energy
    /// never starts anew
    std::function<double(GroundPoint)> findsLap;
    /// A car's of 2026: its orders, and what it may do where it is
    EnergyOrders energy;
    /// The energy a lap may use starts anew
    /// @param atLine by driving over it
    void startLapEnergy(bool atLine = false);
    /// The motor won't help before the car is faster, in 2026
    void startFromRest();
    /// What this lap may put into the battery (J)
    double lapCharge() const;
    /// With a battery that isn't empty, and under the rules of 2026 once it is fast enough after a start
    bool canBoost() const;
    /// Called from `step` at the start of each hit, and when one gets a lot harder
    std::function<void(const WallImpact&)> onWallImpact;
    void refit();
    /// The wheels that the engine drives, left and right: of the main axle, with four-wheel drive
    std::array<std::size_t, 2> driven() const;

    /// A place along a line that the car is moved to, instead of being driven there
    struct RailStep {
        /// m/s
        double speed = 0.0;
        // rad, and rad/s
        double heading = 0.0;
        double slope = 0.0;
        double turning = 0.0;
    };
    /// Only what its use of fuel follows from: speed, air, loads, the tyres' warmth, gear and revs
    void rideOnRails(const RailStep& to, double time);
    /// Of the engine's power, what it takes to go on like that. After `rideOnRails`
    /// @param gaining, sideways m/s²
    double shareOnRails(double speed, double gaining, double sideways, double slope) const;
    /// The engine's on rails at a throttle, by the speed it turns at (W)
    double powerOnRails(double throttle) const;

private:
    double limiterOnRails() const;
    /// The body's, in the world
    struct Axes {
        Vector3 left;
        Vector3 up;
        Vector3 forward;
    };
    /// One wheel in one part of a step
    struct Footing {
        WheelStance stance;
        /// Of the tyre, without load
        double radius = 0.0;
        // Directions, one long: out of the road, and the wheel's along it
        Vector3 normal;
        Vector3 forward;
        Vector3 left;
        /// The contact patch's middle
        Vector3 patch;
        /// What the driver asks of this wheel's steering
        double asked = 0.0;
        double wetness = 0.0;
        double water = 0.0;
        // What the tyre gives: along and to the left, less the water's
        double along = 0.0;
        double sideways = 0.0;
        double waterDrag = 0.0;
    };
    struct Friction {
        double x = 0.0;
        double y = 0.0;
        /// Without load, camber and slip
        double base = 0.0;
    };
    /// Of a tyre for small slips, sideways and along
    struct Stiffness {
        double y = 0.0;
        double x = 0.0;
    };
    struct Engine {
        double torque = 0.0;
        /// Of it, what isn't a hybrid's motor's
        double ownTorque = 0.0;
        /// Of the crankshaft when its torque was worked out, 50 rad/s at least
        double speed = 0.0;
    };
    using PerWheel = std::array<double, 4>;

    // vehicle.cpp
    void findAxes();
    void computeStatics();
    double staticPitchSine() const;
    void clearMovement();
    struct Slope {
        double grade = 0.0;
        double bank = 0.0;
    };
    Slope slopeAt(GroundPoint where, double heading, double height);
    /// How one part of a step looks at the ground
    struct Looking {
        bool now = true;
        /// Seconds since it last did
        double since = 0.0;
        /// The step's first part
        bool first = true;
    };
    void part(double time, const DriverInput& input, const Looking& looking);
    void placeMounts(const Looking& looking);
    bool findGround(VehicleWheel& wheel);
    const std::array<WheelStance, 2>& rearStances();
    void climb(VehicleWheel& wheel, double time) const;
    void pressSprings(double time, const std::array<WheelStance, 4>& stances);
    void pressSprings(const AxleData& axle, VehicleWheel& left, VehicleWheel& right, double leftLeverage,
                      double rightLeverage, double pitching, double time, double heaveGap) const;
    void pushHub(VehicleWheel& wheel, const Footing& on, const Vector3& force, double time);
    void twistBody(double time);
    /// From the car's data
    void setTwist();
    void move(double time);
    void addForce(const Vector3& force, const Vector3& point);
    double rollMoment(const Vector3& force, const Vector3& point) const;
    void addRoll(const VehicleWheel& wheel, double moment);
    double axleTwist(bool front) const;
    double sprungMass() const;
    const AxleData& axle(const VehicleWheel& wheel) const { return wheel.front ? car_.front : car_.rear; }
    const Tyre& tyre(const VehicleWheel& wheel) const { return tyres_[wheel.front ? 0 : 1]; }
    WheelGround groundUnderWheel(const VehicleWheel& wheel) const;
    void touchFloor(double time, bool first);
    void touchSkidBlocks(double time, bool first, const AeroData::Plank& plank);
    void finishStep(const Vector3& before);

    // vehicle_tyres.cpp
    double tyreRate(const VehicleWheel& wheel) const;
    void pressTyre(VehicleWheel& wheel, Footing& on, double time);
    void pointWheel(VehicleWheel& wheel, Footing& on, double time);
    void slipTyre(VehicleWheel& wheel, const Footing& on, double time) const;
    Friction frictionOf(VehicleWheel& wheel, const Footing& on, std::size_t index);
    void gripTyre(VehicleWheel& wheel, Footing& on, std::size_t index, double time);
    void twistTyre(VehicleWheel& wheel, const Footing& on, Stiffness stiffness, double time) const;
    /// What the wheel does to the steering (Nm)
    double steeringTorque(VehicleWheel& wheel, const Footing& on) const;
    double waterUnder(std::size_t wheel) const;
    double wetnessUnder(std::size_t wheel) const;

    /// Its place in the lap, and the flaps
    void followLap(const DriverInput& input);

    // vehicle_gears.cpp
    void readShifts(const DriverInput& input);
    void shift(const DriverInput& input);
    void shiftByItself(const DriverInput& input);
    void pull(int direction);
    void putInNeutral();
    bool shiftTo(int gear);
    bool wantsKickdown(const AutoShiftInput& car) const;

    // vehicle_controls.cpp
    /// What the car's own electronics set for the next step
    void runControls(const DriverInput& input);
    ControlReadings controlReadings(const DriverInput& input) const;
    void resetControls();

    // vehicle_drive.cpp
    void drive(double time, const DriverInput& input, const PerWheel& roadTorque);
    /// Whether the driver works the clutch
    bool ownClutch() const { return !setup.automaticClutch && !setup.automaticGearbox; }
    double closeClutch(const DriverInput& input, double rpm) const;
    double closeClutchByItself(const DriverInput& input, double rpm) const;
    double openThrottle(double time, const DriverInput& input, double rpm, double speed, bool shiftingDown);
    /// `VehicleSetup::wastegate` within its limits
    double wastegate() const;
    /// The share of its torque that an engine has while its turbos are behind
    struct Boosted {
        double share = 1.0;
        /// What it loses by that
        double missing = 0.0;
    };
    Boosted torqueForBoost(double rpm, double plate) const;
    void spool(double time);
    double limiterShare(double rpm) const;
    /// The torque that the rules' cap on the driven shafts' power leaves (Nm)
    double mostTorque(double rpm, double speed) const;
    /// Puts out the engine for the pit lane, or starts it again
    void runElectric(double time);
    /// What traction control leaves of the engine's and of the motor's torque
    struct Shares {
        double engine = 1.0;
        double motor = 1.0;
    };
    Shares shareCut(double time, const DriverInput& input, double cut, bool shifting);
    /// Of the motor, before the rev limiter and the cap. `missing`: of the engine's torque, by its turbos
    double motorTorque(const DriverInput& input, double rpm, const Engine& engine, double clutch,
                       double share, double missing) const;
    void useBattery(double time);
    /// What the web's Formula 1 cars do in place of the dials: see vehicle_energy.cpp
    struct Asked {
        /// At the crankshaft, below 0 to charge (W)
        double power = 0.0;
        /// It may help: then it also fills in for the turbo
        bool helps = false;
        /// Of `power`, by lifting off alone
        double lifting = 0.0;
    };
    const FormulaEnergy::Mode* formulaMode() const;
    bool isOf2026() const { return car_.hybrid && car_.hybrid->formula && car_.hybrid->formula->of2026; }
    /// The engine as `formulaTorque` finds it
    struct Burning {
        double time = 0.0;
        double rpm = 0.0;
        /// rad/s, and never none
        double speed = 0.0;
        double clutch = 1.0;
        double plate = 0.0;
        /// Its torque with all the throttle
        double most = 0.0;
        // What traction control leaves of its torque and of the motor's
        double engineShare = 1.0;
        double motorShare = 1.0;
        /// Of its torque, by its turbos
        double missing = 0.0;
        bool upCut = false;
        // Nm now, and without traction control
        double torque = 0.0;
        double uncut = 0.0;
    };
    Asked askOfMotor(const DriverInput& input, const Burning& engine);
    /// Of the rules of 2026 (W)
    double askOfControl(const DriverInput& input, const Burning& engine);
    double formulaTorque(const DriverInput& input, Burning& engine);
    /// The engine burns more than the driver asks for, and the motor turns that into charge
    /// @return the motor's torque, less than before by what the engine's is more
    double chargeByEngine(const DriverInput& input, Burning& engine, double torque, double asked);
    double chargeRoom() const;
    double wetShare() const;
    void burnExhaust(double rpm, double plate, double clutch, bool upCut);
    void spinTurbo(double time);
    void useFormulaBattery(double time);
    /// The differential's plates now: with power, and without
    std::array<double, 2> platesOf(const DriverInput& input) const;
    double frontShareOfBrakes(const DriverInput& input) const;
    void warmCoolant(double time);
    /// Of its torque, that the engine keeps when its coolant is hot
    double coolantShare() const;
    bool shiftingDown() const;
    Engine runEngine(double time, const DriverInput& input, double rpm, double speed, double& clutch);
    void brake(double time, const DriverInput& input, double engineBraking);
    void lockByBrakes(bool power);
    void turnWheels(double time, const Engine& engine, double clutch, const DriverInput& input,
                    const PerWheel& roadTorque);
    /// Turns of the engine for one of the wheels: negative in reverse, 0 in neutral
    double ratio() const;
    double roadRpm(int gear, double speed) const;
    int gearForSpeed(double speed) const;
    /// Of the other axle
    std::array<std::size_t, 2> notDriven() const;
    /// Their mean (rad/s)
    double drivenSpin() const;

    // vehicle_air.cpp
    void pushAir(double time);
    /// The car's place in the air
    struct Air;
    double towShare() const;
    /// What the garage's openings add, as `AeroData`'s own
    struct Opened {
        double drag = 0.0;
        double front = 0.0;
        double rear = 0.0;
    };
    Opened opened() const;
    Air airNow(double frontPoint, double rearPoint);
    void pushByWings(double time, const Air& air);
    void pushByMap(double time, const Air& air, const AeroMap& map);
    Vector3 onFloor(double forwards) const;
    void dragAlong(const Vector3& air, double speed, double force, double height);
    void pushFromSide(const Vector3& air);

    // vehicle_walls.cpp
    void makeOutline(const Compound& compound);
    void touchWalls(double time, const Vector3& before, const Quaternion& turnedBefore);
    double hitWall(const Vector3& arm, GroundPoint normal);
    void knock(const Vector3& impulse, const Vector3& arm);
    Vector3 turnedBy(const Vector3& impulse) const;
    double easeAlong(const Vector3& arm, const Vector3& direction) const;

    // vehicle_heat.cpp
    void resetTyres();
    bool tyresAreSane() const;
    void heat(double time);
    struct TyreWork;
    void heatTyre(VehicleWheel& wheel, const TyreWork& work) const;
    double wearTyre(VehicleWheel& wheel, const TyreWork& work) const;
    void grindFlat(VehicleWheel& wheel, const TyreWork& work) const;
    void roughenTyre(VehicleWheel& wheel, const TyreWork& work, double marbles) const;
    void heatBrake(VehicleWheel& wheel, const TyreWork& work, double speed) const;

    CarData car_;
    Ground* ground_;
    const RoadRoughness* roughness_ = nullptr;
    const Walls* walls_ = nullptr;
    std::unique_ptr<OtherPhysics> other_;

    // ---- Made from the car's data
    std::array<Tyre, 2> tyres_;
    std::array<Suspension, 2> suspensions_;
    BrakeLags brakeLags_;
    SideAir sideAir_;
    Curve power_;
    Curve overrun_;
    Curve throttle_;
    std::optional<Curve> torqueForGear_;
    std::optional<Curve> powerCap_;
    std::optional<Curve> powerCapForSpeed_;
    struct Motor {
        Curve drive;
        Curve charge;
        Curve forGear;
        // With `FormulaEnergy`: by speed in each mode, and the exhaust's by rpm
        std::vector<Curve> forSpeed;
        std::optional<Curve> exhaust;
        /// As `FormulaEnergy::Mode::managed`
        struct Managed {
            Curve driveAbove;
            Curve chargeBelow;
        };
        std::vector<std::optional<Managed>> managed;
    };
    std::optional<Motor> motor_;
    /// The motor brakes the car as it rolls, in the part of a step under way
    bool lifts_ = false;
    // Of 2026. How much faster the engine got over the last part of a step (rad/s)
    double gained_ = 0.0;
    /// What the brake pedal asks of the motor (W)
    double brakingPower_ = 0.0;
    /// What braking could have charged on each part of the lap (J), in this one and in the last whole one
    static constexpr std::size_t kLapParts = 64;
    std::array<double, kLapParts> lapBraking_{};
    std::array<double, kLapParts> lastBraking_{};
    bool knowsBraking_ = false;
    bool fromLine_ = false;
    /// W
    double peakPower_ = 1.0;
    /// `FourWheelDrive::mostByGear`
    std::optional<Curve> couplingByGear_;
    struct Controls {
        RunningControl locking;
        RunningControl brakeShare;
        RunningControl rearSteer;
        RunningControl turningBrake;
    };
    Controls controls_;
    struct Wing {
        Curve lift;
        Curve drag;
        Curve liftForHeight;
        Curve dragForHeight;
        std::optional<Curve> liftForYaw;
        std::optional<Curve> dragForYaw;
    };
    std::vector<Wing> wings_;
    struct MapLean {
        explicit MapLean(const AeroMap::Lean& lean)
            : lift(lean.lift), drag(lean.drag), balance(lean.balance) {}
        Curve lift;
        Curve drag;
        Curve balance;
    };
    /// With a map of lift and drag: for roll, and for air from the side
    std::optional<std::array<MapLean, 2>> mapLeans_;
    /// Where barriers touch the car, from its centre, and which of them go round it in order
    std::vector<Vector3> outline_;
    std::vector<std::size_t> outlineOrder_;
    double outlineRadius_ = 0.0;
    double toFront_;
    double toRear_;
    double lock_;
    // Of the body's twist: Nm/rad, Nms/rad, and the most (rad)
    double twistStiffness_ = 0.0;
    double twistDamping_ = 0.0;
    double twistFrontShare_ = 0.46;
    double twistMost_ = 0.0;
    /// Degrees, nose down
    double staticRake_;

    // ---- With the fuel
    double fuel_ = 0.0;
    double mass_;
    /// kg m², about the car's own axes
    Vector3 inertia_;
    /// From rest to where each axle's heave spring starts
    std::array<double, 2> heaveGap_{};

    // ---- Now
    VehicleState state_;
    Axes axes_;
    /// While `place` lets the suspension settle
    bool held_ = false;
    bool placed_ = false;
    /// By the car's own electronics in this step. Missing: as the car's data has it
    struct Controlled {
        std::optional<double> locking = std::nullopt;
        std::optional<double> brakeShare = std::nullopt;
        double rearSteer = 0.0;
        double turningBrake = 0.0;
    };
    Controlled controlled_;
    /// Over the ground, while it is carried (m)
    std::optional<double> carriedAt_;
    /// Asked of the steering in the step before. NaN without one
    double lastAsked_ = std::numeric_limits<double>::quiet_NaN();
    DriverInput lastInput_;
    double askedRate_ = 0.0;
    struct Shifts {
        bool up = false;
        bool down = false;
        bool neutral = false;
        int select = 0;
        bool flaps = false;
    };
    Shifts shiftsBefore_;
    // About the car's length, on each end of the body
    double frontRoll_ = 0.0;
    double rearRoll_ = 0.0;
    // Over the parts of a step
    double steeringSum_ = 0.0;
    // And of a frame
    double frameSteeringSum_ = 0.0;
    int frameSteeringParts_ = 0;
    double engineWork_ = 0.0;
    double shaftWork_ = 0.0;
    int parts_ = 0;

    // ---- With the lighter physics
    unsigned lightSteps_ = 0;
    /// Seconds since the ground was looked for
    double sinceLook_ = 0.0;
    /// Flat ground through a place where it was found
    struct Plane {
        bool found = false;
        GroundPoint place;
        double height = 0.0;
        Vector3 normal{0.0, 1.0, 0.0};
        double at(const Vector3& point) const;
    };
    /// Under each wheel
    std::array<Plane, 4> planes_;
    /// Under the floor's ends, or its skid blocks
    std::array<Plane, 4> floorPlanes_;
    /// The rear links as they were last worked out, and for which travels and loaded radii
    std::array<WheelStance, 2> rearStances_;
    std::array<double, 4> rearStancesFor_{std::numeric_limits<double>::quiet_NaN(),
                                          std::numeric_limits<double>::quiet_NaN(),
                                          std::numeric_limits<double>::quiet_NaN(),
                                          std::numeric_limits<double>::quiet_NaN()};
};

} // namespace lcd
