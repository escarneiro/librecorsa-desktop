#pragma once

#include "sim/car_damage.hpp"
#include "sim/car_pose.hpp"
#include "sim/car_recovery.hpp"
#include "sim/driven_car.hpp"
#include "sim/force_meter.hpp"
#include "sim/own_race.hpp"
#include "sim/pit_stop.hpp"
#include "sim/qualifying.hpp"
#include "sim/surface.hpp"
#include "sim/track_limits.hpp"
#include "sim/tyre_marks.hpp"
#include "sim/tyre_slip.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

namespace lcd {

/// What others need of a driven car at one moment: to draw it, and for the instruments
/// One tyre and its brake as the web version's telemetry has them, rounded as there (°C, psi)
struct TyreReading {
    /// Of the tread: 0.6 of its surface and 0.4 of its core, whole
    double temp = 0.0;
    /// The surface's strips, left to right as seen from behind
    std::array<double, 3> bands{};
    /// Of the most worn strip, whole
    double wearPct = 0.0;
    /// And of each, as `bands`
    std::array<double, 3> wears{};
    // From 0 to 1, to 3 places
    double flatSpot = 0.0;
    double graining = 0.0;
    double blistering = 0.0;
    double dirt = 0.0;
    /// To 1 place
    double psi = 0.0;
    /// Hot, for the most grip
    double bestPsi = 0.0;
    // The disc's, whole
    double brake = 0.0;
    double brakeCore = 0.0;
    /// The pads' grip as a share of the best, to 3 places
    double padGrip = 1.0;
};

struct RaceState;

/// For whoever sets the car up: the HUD's "Suspension & aero"
struct ChassisReading {
    /// Of each wheel, how far it still may go up to its bump stop: below 0 it presses on it (m)
    std::array<double, kWheels> stopGaps{};
    /// Of the most force that each tyre has, the share in use
    std::array<double, kWheels> gripUsed{};
    /// Of the floor over the road, between the axles (m)
    double height = 0.0;
    // And over each axle (m)
    double frontHeight = 0.0;
    double rearHeight = 0.0;
    /// The front's share of the downforce (percent), 0 without any
    double balance = 0.0;
    /// N
    double downforce = 0.0;
    /// What the differential holds the driven wheels together with (Nm)
    double locking = 0.0;
    /// It touches a barrier
    bool wall = false;
};

/// A hybrid's electric motor and its battery, as the web version's telemetry has them
struct MotorReading {
    /// Of the battery (percent)
    double charge = 0.0;
    /// kW: below 0 it charges the battery
    double power = 0.0;
    double rpm = 0.0;
    /// It drives alone, the engine off
    bool alone = false;
};

/// A single-seater's battery in the driver's hands
struct BoostReading {
    /// The battery gives all it may: by the boost, or the overtake mode
    bool pushes = false;
    /// 2026: the boost itself
    bool boosts = false;
    /// Race control calls the road slippery
    bool lowGrip = false;
    enum class Overtake {
        /// There is none, or it is on all the time: outside of a race
        None,
        On,
        ByItself,
        Available,
        Locked,
        LowGrip
    };
    Overtake overtake = Overtake::None;
    bool of2026 = false;
    /// The driver's button, as the car has it: the boost of 2026, before that the battery's all
    bool on() const { return of2026 ? boosts : pushes; }
    bool overtakes() const { return overtake == Overtake::On || overtake == Overtake::ByItself; }
    /// What the lap's rules leave (J), where they set a limit
    std::optional<double> toGive{};
    std::optional<double> toCharge{};
    std::optional<double> lapCharge{};
};

struct DriveState {
    CarPose pose;
    /// Where and how it moves along the circuit
    CarPlace place;
    LapTimes times;
    /// What an accelerometer fixed to the body reads along the body's own up: 1 at rest on level ground, more
    /// over a bump, 0 in the air. Downforce doesn't show in it.
    double chassisG = 1.0;
    /// rad/s, + forward
    std::array<double, kWheels> wheelSpeeds{};

    /// 0 is neutral, -1 reverse
    int gear = 0;
    double engineRpm = 0.0;
    /// kg
    double fuel = 0.0;
    // Shares that the aids leave: below 1 they are working
    double traction = 1.0;
    double brakes = 1.0;
    /// And what the ABS leaves to each wheel
    std::array<double, kWheels> wheelBrakes{1.0, 1.0, 1.0, 1.0};
    /// The player's levels of the aids
    AidLevels aids;
    bool autopilot = false;
    /// Each tyre's slip, as the web version's telemetry has it: the load in whole newtons, all on the road
    std::array<WheelSlip, kWheels> slips{};
    /// The pedals as the car took them, 0 to 1 (the aids' cuts come after)
    double throttle = 0.0;
    double brake = 0.0;
    /// As the player gave them, before the aids (the web's telemetry has these); the autopilot's while it
    /// drives
    std::array<double, 2> pedals{};
    /// Put somewhere since its last step
    bool placed = false;
    /// Lost under the road and put back on it in the last frame: the web's telemetry is then what the
    /// placement left, the settling's mean force and the car's own pedals
    bool putBack = false;
    /// The player's pedal, whatever the car makes of it: 1 when it is down
    double clutch = 0.0;
    /// How far the car's own is closed, 1 for all of it
    double clutchGrip = 1.0;
    /// What the player steers with, before the steering assist: a key, the stick or the rim, -1 to 1. None
    /// while somebody else drives
    std::optional<double> steerInput;
    /// The front wheels' angle at full lock (degrees)
    double steeringLock = 0.0;
    /// The front brakes' share as the player set it (percent, to 1 place)
    double brakeBias = 56.0;
    /// The engine map that the player chose, 1 to 5
    int engineMap = 1;
    /// The steering's torque from the tyres over the last step, -1 to 1, + turning the rim right (the web's
    /// `ffbTorqueNorm`, before the wheel's settings shape it)
    double steeringTorque = 0.0;
    /// Of the steering wheel's force, while the player feels it
    std::optional<ForceReading> force;
    bool stalled = false;
    /// Against barriers, since the car was last put somewhere (DrivenCar::hardWallHits)
    std::uint64_t hardHits = 0;
    /// And other cars, of the computer's only: once a step in which they touch
    std::uint64_t touches = 0;
    /// The player's, by another player's (OnlineCars): how many, and how fast they closed the last time
    /// (m/s), and on whom (as ReplayCar::id)
    struct Touched {
        std::uint64_t times = 0;
        double speed = 0.0;
        int car = 0;
    } touched;
    /// The player's car was put somewhere, not driven there: how many times
    std::uint64_t placements = 0;
    ChassisReading chassis;
    /// The driven wheels': their mean speed (rad/s; NaN if nobody knows), and the torque of both (Nm,
    /// negative on the overrun)
    double shaftSpeed = 0.0;
    double shaftTorque = 0.0;
    /// What a boost gauge shows: the air's pressure is 1 bar
    double boostBar = 1.0;
    std::optional<MotorReading> motor;
    /// Of a car whose flaps open on the straights
    struct FlapReading {
        bool open = false;
        /// They may open now, or will at the stretch ahead
        bool available = false;
        bool queued = false;
        /// As in 2026 (FlapData)
        bool onStraights = false;
        std::optional<DrivenCar::FlapWord> word{};
    };
    std::optional<FlapReading> flaps;
    /// What the player has set, and a single-seater's way with its battery
    GarageTuner dials{};
    std::optional<EnergyMode> energyMode;
    std::optional<BoostReading> boost;
    /// How far each wheel is pressed up from rest, to a hundredth of a mm (mm)
    std::array<double, kWheels> travels{};
    /// How fast each wheel's suspension is compressed (m/s)
    std::array<double, kWheels> travelSpeeds{};
    /// What each wheel is on, or was last on when in the air
    std::array<Surface, kWheels> surfaces{};
    /// Where each wheel hangs from the body, in the world: over its tyre
    std::array<Vector3, kWheels> wheelPlaces{};
    /// How each tyre slides, for its marks
    std::array<TyreSlide, kWheels> slides{};
    std::array<TyreReading, kWheels> tyres{};
    /// The front tyres' best temperatures, low and high
    std::array<double, 2> tyreWindow{};

    /// The hour and the weather on the circuit, if it has them (DrivenCar::setWeather)
    std::optional<WeatherNow> weather;
    /// How wet the road under it is, 0 to 1
    double wetness = 0.0;
    /// What the cars ahead throw up around it from a wet road, 0 to 1
    double spray = 0.0;
    // How warm the air and the road are (°C)
    double air = 0.0;
    double road = 0.0;

    /// The tyres on it
    CompoundSlot compound = CompoundSlot::Soft;
    /// The player's stops; none on a circuit without a pit lane, unless the limiter is on
    std::optional<PitReading> pit;
    /// The car can't go on, and how to get it to the pits
    std::optional<RecoveryReading> recovery;
    /// What is broken; none while the car is as new, or only scratched
    std::optional<DamageReading> damage;
    /// It is out, and waits for a new run (PitCrew::wrecked)
    bool wrecked = false;

    /// The race that it is in. Looked at some twenty times a second; the lights each time that they change
    std::shared_ptr<const RaceState> race;
    /// The player's own part of a room's race
    std::optional<OwnRace::Reading> ownRace;
    /// The qualifying before it, until the race lines up
    std::optional<QualifyingReading> qualifying;
    /// `DriveThread::measureUsualLap`'s (ms), once it is known
    std::optional<double> usualLap;
    /// What the weather leaves of that lap's pace, once that is known
    double weatherPace = 1.0;
    /// The player's track limits
    LimitsReading limits{};
    /// Its race is over: the autopilot takes it round, or stops it, whatever the player does
    bool coolsDown = false;

    /// For the braking guide shown to the player (LiveGuide)
    GuideReading guide;

    /// Steps of `kVehicleStep` since the drive began
    std::uint64_t steps = 0;
};

DriveState stateOf(const DrivenCar& car);
CarShape shapeOf(const CarData& car);

/// The pose a moment later, or earlier, if the car goes on as it does. For the time between steps and the
/// moment a picture is for: a few hundredths of a second at most.
CarPose carriedOn(const DriveState& state, double seconds);

} // namespace lcd
