#pragma once

#include "core/curve.hpp"
#include "sim/brake_disc.hpp"
#include "sim/setup_data.hpp"
#include "sim/speed_plan.hpp"
#include "sim/steering_torque.hpp"
#include "sim/suspension.hpp"
#include "sim/suspension_flex.hpp"
#include "sim/tyre_data.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// What a car's files say about it: the web's `CarPhysicsConfig` and the part of `CarSimProfile` that drives.
/// `content/car_file.hpp` fills it. Metres, kg, N, Nm and seconds; y is up, and forwards is positive. Engine
/// speeds are rpm, as in the files.
///
/// For later, with the first car that has it: electric drive, and Formula 1's energy rules of 2026.
namespace lcd {

struct FuelTank {
    // From the centre of mass of the car without fuel
    double up = 0.0;
    double forwards = 0.0;
};

/// The body between the axles twisting like a spring
struct BodyTwist {
    /// Nm/degree
    double stiffness = 0.0;
    /// Nms/degree
    double damping = 0.0;
    /// Of the body's roll inertia
    double frontShare = 0.46;
    /// Degrees
    double most = 2.5;
    /// Of the stiffness, as the garage sets it: from 0.25 to 2.5
    double scale = 1.0;
};

/// Half of an outline around the body, seen from above
struct BodyPlanPoint {
    double halfWidth = 0.0;
    /// From halfway between the axles
    double forwards = 0.0;
};
using BodyPlan = std::vector<BodyPlanPoint>;

struct ChassisData {
    /// With the driver, without fuel
    double mass = 0.0;
    /// The front axle's share of the weight on the springs
    double frontWeight = 0.0;
    double wheelbase = 0.0;
    /// Of the centre of mass over the ground, at rest
    double gravityHeight = 0.0;
    // kg m²
    double pitchInertia = 0.0;
    double rollInertia = 0.0;
    double yawInertia = 0.0;
    FuelTank fuelTank;
    /// Empty: its outline comes from the axles, tyres and wings
    BodyPlan plan;
    /// Missing: it doesn't twist
    std::optional<BodyTwist> twist = std::nullopt;

    /// Of the road wheels at full lock (degrees)
    double steeringLock = 0.0;
    /// Of the steering wheel, for each degree of the road wheels
    double steeringRatio = 12.6;
    /// Of a front wheel, for its own side force (degrees/kN)
    double steeringFlex = 0.0;
    std::optional<PowerSteering> powerSteering = std::nullopt;
    // For the force feedback only
    double steeringTrail = 0.012;
    /// The torque that a steering wheel plays with all it has
    double fullTorque = 600.0;
};

struct BumpStop {
    /// From rest to where it touches
    double gap = 0.0;
    /// N/m
    double rate = 0.0;
    /// And more for each metre it is pressed
    double rateGrowth = 0.0;
    /// Taken off `gap`
    double packers = 0.0;
    /// Ns/m, and more for each metre
    double damping = 2400.0;
    double dampingGrowth = 60000.0;
    // What is left of its force and damping on the way back
    double forceBack = 0.55;
    double dampingBack = 0.15;
    /// A second one, farther up, without damping
    struct Hard {
        double gap = 0.0;
        double rate = 0.0;
    };
    std::optional<Hard> hard = std::nullopt;
};

/// Ns/m at the wheel, softer or harder past a speed (m/s)
struct Damper {
    double slowBump = 0.0;
    double fastBump = 0.0;
    double slowRebound = 0.0;
    double fastRebound = 0.0;
    double bumpKnee = 0.0;
    double reboundKnee = 0.0;
};

/// A spring that both wheels of an axle press together
struct HeaveSpring {
    double rate = 0.0;
    double rateGrowth = 0.0;
    /// From rest to where it starts
    double gap = 0.0;
    double packerGap = 0.0;
    double packerRate = 0.0;
    Damper damper;
};

struct AxleData {
    /// Between the middles of its tyres
    double track = 0.0;
    /// Wheel, tyre, hub and brake of one side
    double hubMass = 0.0;
    /// Of one wheel, spinning (kg m²)
    double wheelInertia = 0.0;
    /// At rest (degrees): negative with the tops inwards
    double camber = 0.0;
    /// Of each wheel at rest, on top of what the links give (rad): positive with the fronts inwards
    double toe = 0.0;
    /// The same, in the web's way: in degrees, and the garage's own goes on top before they are turned into
    /// rad
    double usualToe = 0.0;
    /// With each metre the wheel goes up (degrees). Only for the steering's gyroscopic torque: what the wheel
    /// does comes from `links`.
    double camberGain = 0.0;
    SuspensionPoints links;
    SuspensionFlex flex;

    /// At the wheel (N/m)
    double springRate = 0.0;
    /// A softer spring in line with that one, until it has given way by `helperTravel`. None when 0.
    double helperRate = 0.0;
    double helperTravel = 0.0;
    BumpStop bumpStop;
    /// Down from rest. Negative: the wheel rests on its stop, and the springs don't hold all of the car.
    double droopTravel = 0.0;
    /// Anti-roll bar (N/m)
    double rollBar = 0.0;
    /// The garage may take the bar off altogether
    bool allowNoArb = false;
    /// None on a suspension that can't have one
    std::optional<HeaveSpring> heave = std::nullopt;
    Damper damper;
    // For one kind of movement of the car
    Damper rollDamper;
    Damper pitchDamper;
};

struct TurboData {
    // Boost with the throttle open: `most` from `referenceRpm` on, below it by their ratio to the power `gamma`.
    // It counts as a share of the air's pressure that the engine's torque grows by.
    double most = 0.0;
    double referenceRpm = 0.0;
    double gamma = 1.0;
    /// Spooling up at `spoolRpm`; slower below it
    double spoolUp = 0.0;
    double spoolRpm = 0.0;
    double spoolDown = 0.0;
    /// At the most boost, over the air's pressure, on a gauge (bar)
    double gaugeMost = 0.0;
    /// The boost asked for goes by plate times speed, and the engine's data is its torque with all of it
    bool throttleInLaw = false;
    /// Keeps the boost up while the throttle is shut
    struct AntiLag {
        double boost = 0.0;
        double belowPlate = 0.0;
        double leastRpm = 0.0;
    };
    std::optional<AntiLag> antiLag = std::nullopt;

    /// What it makes at this engine speed after a while with the throttle open
    double steadyBoost(double rpm) const;
    /// And what it asks for with the throttle plate at `plate`
    double askedBoost(double rpm, double plate) const;
};

struct EngineData {
    /// rpm against kW
    CurvePoints power;
    /// rpm against Nm that it brakes with, without throttle
    CurvePoints overrun;
    /// Pedal against throttle
    CurvePoints throttle;
    /// Gear against share of the torque
    std::optional<CurvePoints> torqueForGear = std::nullopt;
    double idle = 0.0;
    /// kg m²
    double inertia = 0.0;
    /// How long the limiter cuts it
    double limiterCut = 0.0;
    /// The share of a change in the air's density that its torque follows
    double airShare = 0.0;
    /// The more torque for each kPa that the air ahead of the car presses into the intake with
    double ramAir = 0.0;
    /// The most power that the rules leave the driven shafts, by the engine's speed (rpm against kW)
    std::optional<CurvePoints> powerCap = std::nullopt;
    /// Times that, by the car's speed (km/h)
    std::optional<CurvePoints> powerCapForSpeed = std::nullopt;
    /// How long the air takes to follow the throttle. Missing: it does at once.
    struct Response {
        double rise = 0.0;
        double fall = 0.0;
    };
    std::optional<Response> response = std::nullopt;
    /// The pedal gets softer in the low gears on a wet road
    bool softInWet = false;
    std::optional<TurboData> turbo = std::nullopt;
    /// Each spools up by itself and adds its boost. Only on an engine with `turbo`
    std::vector<TurboData> moreTurbos;
};

/// How a Formula 1 car shares out its battery over a lap: the driver's choice
enum class EnergyMode : std::uint8_t { Push, Race, Balanced, LiftAndCoast, Charge };
inline constexpr std::size_t kEnergyModes = 5;
/// Its place on the driver's dial, which goes the other way round, and back
constexpr double energyOnDial(EnergyMode mode) {
    return static_cast<double>(kEnergyModes - 1 - static_cast<std::size_t>(mode));
}
constexpr EnergyMode energyAt(double dial) {
    const double most = static_cast<double>(kEnergyModes - 1);
    const double at = dial > 0.0 ? (dial < most ? dial + 0.5 : most) : 0.0;
    return static_cast<EnergyMode>(kEnergyModes - 1 - static_cast<std::size_t>(at));
}
/// As the web version's data and its steering wheels name them
inline constexpr std::array<std::string_view, kEnergyModes> kEnergyModeNames{"PSH", "RAC", "BAL", "LIC",
                                                                             "CHR"};

/// A hybrid without dials, under the energy rules of Formula 1
struct FormulaEnergy {
    struct Mode {
        // Of the motor's power: in all, and by speed (km/h)
        double share = 1.0;
        CurvePoints forSpeed{{0.0, 1.0}, {1.0, 1.0}};
        /// It helps the engine only above this share of the battery
        double leastCharge = 0.0;
        // Of the charging, on the brakes and with the throttle shut
        double braking = 1.0;
        double lifting = 1.0;
        // Charging while the engine drives: flat out in top gear, and with the throttle part open (W)
        double flatOut = 0.0;
        double partThrottle = 0.0;
        /// Of the engine's own braking
        double overrun = 1.0;
        /// Steps of `BrakeData::shareStep`
        double brakeSteps = 0.0;
        /// Only with `of2026`: where on the lap the motor helps or charges, against the battery's charge from
        /// 0 to 1: by what a MJ is worth there (s). Missing: it always helps
        struct Managed {
            CurvePoints driveAbove;
            CurvePoints chargeBelow;
        };
        std::optional<Managed> managed = std::nullopt;
    };
    std::array<Mode, kEnergyModes> modes;
    const Mode& mode(EnergyMode which) const { return modes[static_cast<std::size_t>(which)]; }
    // What the motor may take out of the battery in a lap, and put into it (J)
    double lapDrive = std::numeric_limits<double>::infinity();
    double lapCharge = std::numeric_limits<double>::infinity();
    /// After standing still the motor helps from this speed on (km/h)
    double startsAt = 0.0;
    /// Below this throttle it charges by what the car loses (W) as it rolls: in top gear
    double liftedBelow = 0.0;
    double liftPower = 0.0;
    /// Or in every gear, with so much torque at the most on the driven axle (Nm)
    std::optional<double> liftTorque = std::nullopt;
    /// A second motor, on the turbo's shaft. What it makes of the exhaust goes to the first one straight away
    /// or into the battery, and counts for neither of the lap's limits. It also keeps the turbo spinning.
    struct OnTurbo {
        /// W, and of it by rpm
        double most = 0.0;
        CurvePoints forSpeed;
        /// What spinning the turbo up takes (W), and how long that takes (s)
        double spinPower = 0.0;
        double spinTime = 0.0;
        /// Of the steady boost, what it holds without throttle
        double floor = 0.0;
    };
    std::optional<OnTurbo> onTurbo = std::nullopt;
    /// The rules of 2026 (`EnergyControl`) in place of those up to 2025
    bool of2026 = false;
};

/// An electric motor on the crankshaft's side of the gearbox, with its battery. The driver dials how much it
/// helps the engine and how much it brakes, or chooses a mode (`formula`).
struct HybridData {
    /// rpm against the most Nm that it drives with, and brakes with
    CurvePoints drive;
    CurvePoints charge;
    /// Gear against share of its power
    CurvePoints forGear{{0.0, 1.0}, {1.0, 1.0}};
    // W
    double mostDrive = 0.0;
    double mostCharge = 0.0;
    /// What the battery holds (J)
    double capacity = 0.0;
    // Of the power, what comes through each way
    double driveEfficiency = 1.0;
    double chargeEfficiency = 1.0;
    /// What is asked of it may not change quicker than this (times a second) below that speed (km/h)
    struct Calm {
        double rate = 0.0;
        double below = 0.0;
    };
    std::optional<Calm> calm = std::nullopt;
    /// Out of the pits without the engine, which starts after `seconds` at `speed` or more, above `most`
    /// (km/h), or with this share of the battery left
    struct PitLane {
        double speed = 0.0;
        double seconds = 0.0;
        double most = 0.0;
        double leastCharge = 0.0;
    };
    std::optional<PitLane> pitLane = std::nullopt;
    /// On the gearbox's side of the clutch: in gear it turns with the wheels, not with the engine
    bool onGearbox = false;
    /// Steps of a dial (kW), and which of them it starts at
    struct Dial {
        std::vector<double> steps;
        std::size_t usual = 0;
        double start() const { return steps[usual]; }
        double nearest(double value) const;
    };
    Dial driveDial;
    Dial chargeDial;
    /// From which it helps (km/h)
    double leastSpeed = 0.0;
    /// Under this share of the battery the motor, not the engine, gives way to the power cap
    double wantedCharge = 0.5;
    /// In place of the dials and of the speed
    std::optional<FormulaEnergy> formula = std::nullopt;
};

struct GearboxData {
    std::vector<double> ratios;
    double reverse = 0.0;
    double finalDrive = 0.0;
    /// Of the torque that reaches the wheels
    double efficiency = 1.0;

    double upTime = 0.0;
    double downTime = 0.0;
    /// Of the torque, while it shifts
    double shiftTorque = 0.0;
    /// Shifting up: how long the engine is cut, and how long no gear is in. Missing on a gearbox that does
    /// without.
    std::optional<double> upCut = std::nullopt;
    std::optional<double> upNeutral = std::nullopt;
    /// Cut by the driver's foot, not by the ignition
    bool upCutByPedal = false;

    /// Seconds from the driver's pull
    struct DownShift {
        double neutralUntil = 0.0;
        double clutchFrom = 0.0;
        double clutchUntil = 0.0;
        /// The throttle that speeds the engine up for the lower gear
        struct Blip {
            double throttle = 0.0;
            double rise = 0.0;
        };
        std::optional<Blip> blip = std::nullopt;
        /// How far above the limiter it may land
        double overrun = -200.0;
    };
    std::optional<DownShift> down = std::nullopt;

    double limiter = 0.0;
    // For shifting by itself
    double shiftUp = 0.0;
    double shiftDown = 0.0;
    std::optional<double> shiftDownBraking = std::nullopt;
    /// Up by the engine's speed while the wheels spin
    bool upWhileSpinning = false;
};

/// Gears that the garage may put in place of the gearbox's own
struct GearSet {
    std::string label;
    std::vector<double> ratios;
    double reverse = 0.0;
    double finalDrive = 0.0;
};

struct ClutchData {
    double most = 0.0;
    // When it works by itself
    double bites = 0.0;
    double closes = 0.0;
    /// What it holds the engine at to start off with full throttle
    std::optional<double> launch = std::nullopt;
    /// Opens before the engine stalls
    bool antiStall = false;
};

/// With ramps and plates
struct DifferentialData {
    /// Friction of each plate's face under power and without
    double power = 0.0;
    double coast = 0.0;
    /// Nm
    double preload = 0.0;
    double faces = 0.0;
    // Degrees
    double powerRamp = 0.0;
    double coastRamp = 0.0;
    /// Of one shaft (Nm/rad and Nms/rad)
    struct Shafts {
        double stiffness = 0.0;
        double damping = 0.0;
    };
    /// Missing: they don't twist
    std::optional<Shafts> shafts = std::nullopt;
    /// Of a road car's stability control: it brakes the faster wheel of an axle that the engine drives
    struct ByBrakes {
        /// How much faster than the other the wheel turns, as a share: from there on, and for all of it
        struct Map {
            /// Nm
            double most = 0.0;
            double from = 0.0;
            double full = 0.0;
        };
        Map power;
        Map coast;
    };
    std::optional<ByBrakes> byBrakes = std::nullopt;
    /// Where its dials stand, from 1 to 12, one for each part of a corner: on the brakes on the way in, in
    /// the middle, and on the throttle on the way out
    double in = 4.0;
    double middle = 5.0;
    double out = 6.0;
    /// The driver has them in the cockpit, and the garage leaves the lock to them
    bool dials = false;
    /// The dials alone say how it locks, not `power` and `coast`; faster than this (km/h) the last one does
    std::optional<double> dialsUntil = std::nullopt;
    /// On the brakes, before the car has turned in: in place of `coast`
    std::optional<double> coastBraking = std::nullopt;
};

/// The axle that the engine doesn't drive itself gets torque too, through a coupling in the middle, while the driven
/// one turns faster and the driver is on the throttle
struct FourWheelDrive {
    /// Nm for each rad/s between the axles, and the most of it, on the axle
    double slope = 0.0;
    double most = 0.0;
    /// The most in each forward gear. Missing: `most`
    std::optional<CurvePoints> mostByGear = std::nullopt;
    /// The most of it the other way round, without throttle: the engine brakes the other axle too
    double mostOverrun = 0.0;
    /// Of the axle that the coupling drives; without shafts that twist
    DifferentialData differential;
};

struct BrakeData {
    /// At full pedal, for one front and one rear wheel
    double most = 0.0;
    double frontShare = 0.0;
    /// Of that share, for one step of the driver's adjustment
    double shareStep = 0.0;
    BrakeMigration migration;
    /// The rear brakes give way to what the engine brakes
    bool byWire = true;
    /// Of each rear wheel; 0 without a handbrake
    double handbrake = 0.0;
    BrakeKind kind;
    // °C
    double startTemperature = 380.0;
    /// When it comes cold out of the garage
    std::optional<double> garageTemperature = std::nullopt;
    // New (mm)
    double frontThickness = 0.0;
    double rearThickness = 0.0;
    // Cooling air
    double ducts = 1.0;
    /// Of the rear's, against the front's
    double rearDucts = 1.0;
};

struct WingData {
    enum class Place { Front, Floor, Rear };
    /// The ride height it feels
    enum class Height { Front, Rear, Middle };

    Place place = Place::Front;
    Height height = Height::Front;
    /// m²
    double area = 0.0;
    /// From the centre of mass
    double forwards = 0.0;
    /// Where its drag acts, over the centre of mass. Missing on them all: with the body's
    std::optional<double> dragHeight = std::nullopt;
    /// Degrees
    double angle = 0.0;
    // Degrees against coefficients. Lift is downwards.
    CurvePoints lift;
    CurvePoints drag;
    // Ride height against their factors
    CurvePoints liftForHeight;
    CurvePoints dragForHeight;
    // And degrees that the air comes from the side
    std::optional<CurvePoints> liftForYaw = std::nullopt;
    std::optional<CurvePoints> dragForYaw = std::nullopt;
    /// What its open flap leaves of both (`FlapData`). Missing: it has none
    struct Open {
        double lift = 1.0;
        double drag = 1.0;
    };
    std::optional<Open> open = std::nullopt;
};

/// Flaps that the driver opens on the straights
struct FlapData {
    /// How long they take to open, or to shut (s)
    double time = 0.0;
    /// They shut below this throttle
    double leastThrottle = 0.0;
    /// As in 2026: both wings' open, on every straight and without earning it; on a slippery road the front
    /// one's alone. Otherwise only the rear one's does, where the circuit has a zone for it
    bool onStraights = false;
};

/// Lift and drag of a whole car, measured at pairs of ride heights
struct AeroMap {
    // Coefficient times area (m²), which the tables multiply
    double lift = 0.0;
    double drag = 0.0;
    // Where the heights are measured from, at the axles: from the centre of mass (m)
    double frontPickup = 0.0;
    double rearPickup = 0.0;
    // The heights (m), rising
    std::vector<double> rearHeights;
    std::vector<double> frontHeights;
    /// A row for each of `rearHeights`, with a number for each of `frontHeights`
    using Table = std::vector<std::vector<double>>;
    Table liftFactor;
    Table dragFactor;
    /// The front's share of the lift
    Table balance;
    /// For degrees of roll, or of air from the left: two factors, and what is added to the balance
    struct Lean {
        CurvePoints lift;
        CurvePoints drag;
        CurvePoints balance;
    };
    Lean roll;
    Lean yaw;
    // How long each force takes to follow
    double frontDelay = 0.0;
    double rearDelay = 0.0;
    double dragDelay = 0.0;
    /// What the open flaps add at each axle and to the drag (m²), when both wings' are open
    struct Open {
        double front = 0.0;
        double rear = 0.0;
        double drag = 0.0;
    };
    Open open;

    struct Reading {
        double lift = 0.0;
        double drag = 0.0;
        double balance = 0.0;
    };
    /// The tables between their heights, level beyond the ends
    Reading at(double frontHeight, double rearHeight) const;
};

struct AeroData {
    // Of the body: coefficient times area (m²). Lift is downwards.
    double frontLift = 0.0;
    double rearLift = 0.0;
    double drag = 0.0;
    /// The lift acts across the air's way past the car, not along the car's own up
    bool liftAcrossAir = false;
    /// Where all of the drag acts, over the centre of mass
    std::optional<double> dragHeight = std::nullopt;
    std::vector<WingData> wings;
    // Of the floor over the ground, at rest
    double frontHeight = 0.0;
    double rearHeight = 0.0;
    /// From the centre of mass
    double floorHeight = 0.0;
    /// In place of the body's lift and drag above and of the wings' own ways with height
    std::optional<AeroMap> map = std::nullopt;
    /// Of what touches the road first: its height, and its ends. Missing: the floor's, at the axles.
    struct Plank {
        double height = 0.0;
        double front = 0.0;
        double rear = 0.0;
    };
    std::optional<Plank> plank = std::nullopt;
    /// Blocks at the plank's corners that get harder the further they are pressed in, and wear off as they
    /// scrape
    struct SkidBlocks {
        double rate = 0.0;
        double hardening = 0.0;
        /// 1/m
        double growth = 0.0;
        double damping = 0.0;
        double friction = 0.0;
        /// How much of them can wear off (mm), and how much does for each MJ
        double thickness = 0.0;
        double wear = 0.0;
    };
    std::optional<SkidBlocks> skidBlocks = std::nullopt;
    /// Times what another car's wake takes off the drag
    double tow = 1.0;
    /// What is left of another car's wake and of damage: times how much each takes off, or adds to the drag
    struct Sensitivity {
        double damageDrag = 1.0;
        double front = 1.0;
        double rear = 1.0;
    };
    std::optional<Sensitivity> sensitivity = std::nullopt;
    /// Coefficients times area (m²) that one more step of the garage's openings adds. With it, the engine's
    /// coolant can get too hot
    struct Cooling {
        double frontDuctDrag = 0.0;
        double frontDuctLift = 0.0;
        double rearDuctDrag = 0.0;
        double rearDuctLift = 0.0;
        double radiatorDrag = 0.0;
        double radiatorLift = 0.0;
    };
    std::optional<Cooling> cooling = std::nullopt;
    /// The air's that the engine's data is for (kg/m³)
    double airDensity = 0.0;
    // From the side, when the data has them: as in `SideAirData`
    std::optional<double> sideArea = std::nullopt;
    std::optional<double> sideForwards = std::nullopt;
    /// Missing: no wing moves
    std::optional<FlapData> flaps = std::nullopt;
};

/// Tyres to choose from
enum class CompoundSlot { Soft, Medium, Hard, Intermediate, Wet };
inline constexpr std::size_t kCompoundSlots = 5;
/// As the web version's data, saved setups and share codes name them
inline constexpr std::array<std::string_view, kCompoundSlots> kCompoundSlotNames{"soft", "medium", "hard",
                                                                                 "intermediate", "wet"};

struct Compound {
    std::string name;
    /// For little space: S, M, H…
    std::string shortName;
    TyreData front;
    TyreData rear;
};

/// ABS and traction control, also on a car that has none, for drivers who want them
struct ElectronicsData {
    // Slip ratios for the levels 12 to 1
    std::vector<double> abs;
    std::vector<double> traction;
    // Times a second that they change their mind
    double absRate = 0.0;
    double tractionRate = 0.0;
    /// Traction control lets through less in a bend
    struct Tightening {
        double gain = 0.14;
        double exponent = 1.3;
        /// The least left of the slip
        double least = 0.42;
    };
    Tightening tightening;
    /// And with the steering wheel turned: down to `least` of it at `full` degrees
    struct Steered {
        double full = 0.0;
        double least = 1.0;
    };
    std::optional<Steered> steered = std::nullopt;
    /// And as the driven wheels slide on a dry road: this much for each peak slip angle past `from`
    struct Slide {
        double gain = 0.0;
        double from = 0.0;
    };
    std::optional<Slide> drySlide = std::nullopt;
    /// The driver has a dial for that slide (`AidLevels::slide`)
    bool slideDial = false;
    /// What level 1 of the traction control is of the tyre's peak, on a car with its own
    std::optional<double> loosestShare = std::nullopt;
    /// ABS as endurance cars have it: each level also has its own way with the rear wheels
    bool enduranceAbs = false;
    /// It closes the throttle, as road cars do, and doesn't cut the ignition
    bool roadTraction = false;
};

/// Where the driver aids' dials stand. 0 is off.
struct AidLevels {
    int traction = 0;
    /// How deep it cuts
    int tractionCut = 0;
    int abs = 0;
    /// How early traction control heeds the driven wheels' slide, on a car with a dial for it. Missing: as
    /// `traction`
    std::optional<int> slide = std::nullopt;
};

/// What the car holds at each speed, measured on flat ground at sea level (the web's `GGV_TABLES`), in g
struct MeasuredLimits {
    /// m/s
    std::vector<double> speeds;
    std::vector<double> cornering;
    std::vector<double> braking;
    /// Flat out, less what holds the car back: under 0 above its top speed
    std::vector<double> accelerating;
    /// Of the grip that a dip's extra load would give, what it does
    double pressedShare = 1.0;
};

/// How quickly a car's held key turns it in, as shares of the keyboard's usual ramp. At first that of a car
/// without its own.
struct KeyboardSteer {
    /// In slow corners, below 60 km/h
    double slow = 1.18;
    /// Above 200 km/h
    double fast = 0.78;
    /// Back to the centre once the key is let go
    double back = 1.1;
};

/// What the autopilot knows about the car
struct AutopilotData {
    /// Of its brakes, in g: at low speed, and what the air adds up to `airSpeed` (m/s) and there
    double braking = 0.0;
    double airBraking = 0.0;
    double airSpeed = 1.0;
    /// Better than the above. Missing for a mod's car, which nobody has measured
    std::optional<MeasuredLimits> limits = std::nullopt;
    /// Those of the car that its pace round a lap is judged by (`OwnPace`): its own, or a mod's base car's
    std::optional<MeasuredLimits> paceLimits = std::nullopt;
    /// More steering for each m/s² of cornering (rad). Missing: from the tyres' stiffness
    std::optional<double> understeer = std::nullopt;
    RacingLine line = RacingLine::F1;
    /// How far onto the flat kerbs of a circuit's model its line may go, as a share of the room there
    double kerbShare = 1.0;
    /// The tallest kerb that its tyres run onto (m)
    double tallestKerb = 0.08;
    /// In a field of cars it changes down where a corner's exit finds it a gear too high (`Vehicle::kickdown`)
    bool kicksDown = true;
    /// Of the aids, when dry and when wet. `traction` is a level of `tractionSlips`, or with that empty of
    /// the driver's scale; `abs` is one of `ElectronicsData::abs`.
    AidLevels dry;
    AidLevels wet;
    std::vector<double> tractionSlips;
};

/// How the drivers of such cars race each other, against a usual one. As it is for road cars
struct RacingManner {
    /// Times how far behind they leave another's tow to pass
    double pullOut = 1.02;
    /// How much more of the braking they take for a pass, as a share of it
    double lateBraking = 0.04;
    /// From 0.5 up they go wide into a corner to come back on its inside
    double cutsBack = 0.85;
    /// Times how hard they cover the inside
    double covers = 0.92;
};

/// What a car's own electronics can go by
enum class ControlInput {
    /// 0, for a table that is one number
    None,
    // Pedals, 0 to 1
    Throttle,
    Brake,
    /// 0 is neutral, -1 reverse
    Gear,
    /// km/h
    Speed,
    Rpm,
    // Of the driven wheels
    MostSlipRatio,
    MeanSlipRatio,
    /// g, whichever way
    LateralG,
    /// Of the steering wheel, from the middle: positive to the right (degrees)
    SteeringAngle,
    /// How much larger the slip angles are at the rear than at the front (degrees)
    Oversteer,
    // Slip angles (degrees)
    MostFrontSlip,
    MeanFrontSlip,
    MostRearSlip,
    MeanRearSlip,
    /// The rear wheels' over the front ones'
    RearSpeedRatio,
    // One front wheel's share of the load on both
    LeftLoadShare,
    RightLoadShare,
};
inline constexpr std::size_t kControlInputs = 18;

/// One table of a `ControlTables`
struct ControlStage {
    ControlInput input = ControlInput::None;
    /// The value so far, instead of adding to it
    bool multiplies = false;
    CurvePoints table;
    // The value so far is kept between these
    double least = 0.0;
    double most = 0.0;
    /// How long the table's value takes to follow (s); at once when 0
    double lag = 0.0;
};

/// A value that a car's own electronics set as it drives, as Assetto Corsa's cars have them: tables one after the
/// other, from 0. Empty: it has no such thing.
using ControlTables = std::vector<ControlStage>;

/// Not in the web version. The importer puts them beside what the web reads (`desktop` in `physics.json`).
struct CarControls {
    /// Nm that hold the driven wheels together, besides what the engine's torque adds
    ControlTables locking;
    /// The front's share of the brakes
    ControlTables brakeShare;
    /// Of both rear wheels (rad): positive to the right
    ControlTables rearSteer;
    /// Brakes one rear wheel to turn the car (Nm): the right one when positive
    ControlTables turningBrake;
};

/// Burnt by the engine's work
struct FuelByWork {
    /// Of the fuel's heat (MJ/kg), what becomes work
    double efficiency = 1.0;
    double heat = 0.0;
    /// The least while it runs (kg/s)
    double idling = 0.0;
};

struct CarData {
    std::string name;
    /// The model it drives as: a mod's is its base car's
    std::string model;
    /// What the garage keeps its setups by: the model, or a mod's own id ("mod:PACKAGE/CAR")
    std::string garageKey;
    /// The axle that the engine drives, or drives first
    bool frontWheelDrive = false;
    ChassisData chassis;
    AxleData front;
    AxleData rear;
    EngineData engine;
    std::optional<HybridData> hybrid = std::nullopt;
    GearboxData gearbox;
    /// To choose from in the garage, the first the gearbox's own. Empty: only the final drive changes
    std::vector<GearSet> gearSets;
    ClutchData clutch;
    DifferentialData differential;
    /// Missing: two wheels are driven
    std::optional<FourWheelDrive> fourWheelDrive = std::nullopt;
    BrakeData brakes;
    CarControls controls;
    AeroData aero;
    std::vector<Compound> compounds;
    /// For each CompoundSlot, which of `compounds`
    std::array<std::size_t, kCompoundSlots> fitted{};

    /// Fuel burnt at full throttle: litres a second for each 1000 rpm. Missing: `fuelFlow`
    std::optional<double> fuelPerSpeed = std::nullopt;
    /// kg/s: by rpm, or the same at every one
    std::optional<CurvePoints> fuelFlowForSpeed = std::nullopt;
    double fuelFlow = 0.0278;
    /// In place of both
    std::optional<FuelByWork> fuelByWork = std::nullopt;
    /// Of what a car on rails would burn, what it does on its own wheels (`driveFuelLap`)
    double fuelOnRails = 1.0;
    /// In the tank at the start (kg)
    double startFuel = 22.0;
    /// How far its steering wheel turns, lock to lock (degrees). A car without a figure has a formula car's.
    double wheelLock = 360.0;
    /// Where its rev lights come on, the first and then all of them (rpm): the dash, the shift warning in the
    /// wheel and the HUD call for a shift at the second. A car without a figure has a formula car's.
    std::array<double, 2> revLights{10500.0, 12350.0};
    /// Engine speeds to hold through a start's lights (rpm), where somebody has tried: see `launchRevs`
    std::optional<std::array<double, 2>> launchRevs = std::nullopt;
    ElectronicsData electronics;
    // For the web's presets of the driver aids
    AidLevels pro;
    AidLevels semiPro;
    AidLevels assisted;
    AutopilotData autopilot;
    RacingManner manner;
    /// For the braking guide. Missing: that of a Formula 1 car
    std::optional<SpeedModel> planning = std::nullopt;
    /// The grip that the steering assist plans with, times the road's: sideways m/s² for each 9.81
    double assistGrip = 1.75;
    KeyboardSteer keyboardSteer;
    /// The engineer's garage
    GarageData garage;
    /// What each `AeroPackage` adds to the angles of the front wing and the rear wing (degrees)
    std::array<std::array<double, 2>, kAeroPackages> aeroPackages{};
    TyreSetupLimits tyreLimits;
    /// How physics V4 is told of the car, as upstream's `serializeCarConfigEnvelopeJson` writes it: a model
    /// by its own envelope, a mod by its changed config on its model's garage. None where V4 can't take it
    std::shared_ptr<const std::string> v4Registration;

    const Compound& compound(CompoundSlot slot) const {
        return compounds[fitted[static_cast<std::size_t>(slot)]];
    }
};

} // namespace lcd
