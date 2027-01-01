#pragma once

#include "core/quaternion.hpp"
#include "sim/tyre_slip.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>

/// Telemetry for dashboards, SimHub, motion rigs and bass shakers: one JSON packet a frame, at most 60 a
/// second, sent over UDP (the web's `telemetry-out.ts` as upstream has it at bac648e5e, with the rev limiter,
/// shift point, number of gears and real pitch and roll). The web's field names and units, which other
/// programs rely on.
namespace lcd {

struct CarData;
struct DriveState;

/// What the packet reads of the car, as the web version's telemetry has it (`CarTelemetry`). NaN, or an empty
/// text, where the car has nothing to say: the packet writes 0 or "" there.
struct TelemetryIn {
    double speedKmh = 0.0;
    double rpm = 0.0;
    double gear = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    /// + to the right
    double steering = 0.0;
    /// 1 for engaged
    double clutch = 0.0;
    /// g: + to the right, + forward
    double lateralG = 0.0;
    double longitudinalG = 0.0;
    /// What an accelerometer on the body reads along its up (g): NaN for none, which the packet sends as 1
    double chassisVerticalG = 1.0;
    double ersBatteryPercent = 0.0;
    bool boosts = false;
    bool drsOpen = false;
    bool absActive = false;
    bool tcActive = false;
    /// "Z_MODE" or "X_MODE"
    std::string aeroMode;
    double fuelKg = 0.0;
    // Front left, front right, rear left, rear right
    std::array<double, 4> tyreTempC{};
    std::array<double, 4> tyrePsi{};
    std::array<double, 4> tyreWearPct{};
    std::array<double, 4> brakeTempC{};
    std::array<double, 4> slipRatios{};
    std::array<double, 4> travelMm{};
    /// "asphalt", "kerb", "runoff" or "grass"
    std::array<std::string, 4> surfaces;
    /// For the balance at the limit (`handlingCues`)
    std::array<WheelSlip, 4> slips{};
    double lap = 0.0;
    double lapTimeMs = 0.0;
    /// NaN for none
    double lastLapMs = 0.0;
    double bestLapMs = 0.0;
    /// 1 for the leader, NaN outside a race
    double position = 0.0;
    /// Around the lap, 0 to 1
    double trackProgress = 0.0;
    bool onKerb = false;
    bool offTrack = false;
    /// The steering's torque from the tyres, -1 to 1, + turning the rim right
    double steeringTorque = 0.0;
};

/// What the packet takes from elsewhere than the car's telemetry
struct TelemetryExtra {
    std::string car;
    std::string track;
    /// The rev dial's top, the limiter and the shift point (rpm), and the forward gears: 0 for unknown
    double maxRpm = 0.0;
    double limiterRpm = 0.0;
    double shiftRpm = 0.0;
    double gearCount = 0.0;
    /// rad/s, + turning right
    double yawRate = 0.0;
    /// rad, from level: + nose up, + right side down (`chassisAngles`)
    double pitch = 0.0;
    double roll = 0.0;
    /// ms since the program began
    double nowMs = 0.0;
};

/// The packet as it is sent, each field rounded as the web's is (`telemetryJson` writes it)
struct TelemetryPacket {
    std::string car;
    std::string track;
    double t = 0.0;
    double speedKmh = 0.0;
    double rpm = 0.0;
    double maxRpm = 0.0;
    double limiterRpm = 0.0;
    double shiftRpm = 0.0;
    double gearCount = 0.0;
    double gear = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    double steer = 0.0;
    double clutch = 0.0;
    double gLat = 0.0;
    double gLon = 0.0;
    double gVert = 1.0;
    double yawRate = 0.0;
    double pitch = 0.0;
    double roll = 0.0;
    double ersPct = 0.0;
    bool boost = false;
    bool drs = false;
    std::string aeroMode;
    double fuelKg = 0.0;
    std::array<double, 4> tyreTempC{};
    std::array<double, 4> tyrePsi{};
    std::array<double, 4> tyreWearPct{};
    std::array<double, 4> brakeTempC{};
    std::array<double, 4> wheelSlip{};
    std::array<double, 4> suspTravelMm{};
    std::array<std::string, 4> surface;
    double lap = 0.0;
    double lapTimeMs = 0.0;
    double lastLapMs = 0.0;
    double bestLapMs = 0.0;
    double position = 0.0;
    double trackPos = 0.0;
    bool kerb = false;
    bool offTrack = false;
    bool abs = false;
    bool tc = false;
    double ffb = 0.0;
    double oversteerPct = 0.0;
    double understeerPct = 0.0;
};

/// The car's balance at the limit, 0 to 1 each, from its tyres' own slip (the web's `handling-cues.ts`): an
/// axle past its tyres' peak while the other still has grip in hand
struct HandlingCues {
    double understeer = 0.0;
    double oversteer = 0.0;
};
HandlingCues handlingCues(const std::array<WheelSlip, 4>& slips);

/// A car's pitch (+ nose up) and roll (+ right side down) from level (rad), from its orientation: forward is
/// its +Z, up its +Y, right its -X
struct ChassisAngles {
    double pitch = 0.0;
    double roll = 0.0;
};
ChassisAngles chassisAngles(const Quaternion& q);

/// What a dashboard is told of a car: the web's figures of the model it drives as, the limiter and gears of
/// its own physics (a mod's file), its shift point held to the limiter
struct TelemetryCar {
    double maxRpm = 0.0;
    double limiterRpm = 0.0;
    double shiftRpm = 0.0;
    double gearCount = 0.0;
};
TelemetryCar telemetryCar(const CarData& car);

/// The car's telemetry as the packet reads it
/// @param lapLength of the circuit (m)
TelemetryIn telemetryIn(const DriveState& state, double lapLength);

TelemetryPacket telemetryPacket(const TelemetryIn& car, const TelemetryExtra& extra);
/// Sent once when driving stops (a pause, a menu, the replay): the last packet with its motion and haptic
/// channels at rest, so rigs and bass shakers settle while dashboards still show the gear, fuel and laps
TelemetryPacket restingPacket(TelemetryPacket last, double nowMs);
/// As JSON.stringify writes it, on one line
std::string telemetryJson(const TelemetryPacket& packet);

/// When to send (the web's `TelemetryOutScheduler`): live packets only while on and driving, no more than
/// `hz` a second, allowing for frames a little early so that a 60 Hz screen doesn't drop to 30; one resting
/// packet when driving stops, then none until it goes on
class TelemetryScheduler {
public:
    enum class Action { Live, Resting, None };

    explicit TelemetryScheduler(double hz = 60.0);
    void reset();
    Action step(double nowMs, bool enabled, bool live);

private:
    double period_;
    double jitter_;
    bool active_ = false;
    std::optional<double> due_;
};

/// The web's port (the F1 games' 20777 is taken by their own tools)
inline constexpr int kTelemetryPort = 20790;

} // namespace lcd
