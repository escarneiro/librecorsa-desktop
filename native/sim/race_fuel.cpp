#include "sim/race_fuel.hpp"

#include "core/jsmath.hpp"
#include "sim/driven_car.hpp"
#include "sim/lap_ring.hpp"
#include "sim/lap_timer.hpp"
#include "sim/own_line.hpp"
#include "sim/own_pace.hpp"

#include <cmath>
#include <limits>

namespace lcd {

namespace {

constexpr double kReserveLaps = 1.0;
/// No driver pushes harder, so none burns more
constexpr double kPace = 1.03;
/// A lap on rails burns a little less than a real one
constexpr double kMargin = 1.04;
/// A car on rails keeps to this share of its plan
constexpr double kOnRails = 0.992;
/// Of the car's measured limits: the fastest that a driver plans on in the dry
constexpr double kGripUsed = 1.0;
/// s
constexpr double kFrame = 1.0 / 60.0;
constexpr double kLongest = 900.0;

/// A car that follows its plan exactly (the web's `stepTrackRail`)
class OnRails {
public:
    OnRails(DrivenCar& car, const Track& track)
        : car_(car), track_(track), limits_(paceLimits(car), kGripUsed),
          plan_(planDrive(track, car.autopilot().line().line(), limits_)), timer_(track), s_(car.place().s),
          lateral_(car.place().lateral), speed_(js::max(0.0, car.vehicle().speed())) {
        timer_.start(s_, false);
    }

    void step(double seconds) {
        const double before = speed_;
        const double wanted = js::max(0.0, along(plan_.speeds) * kOnRails * kPace);
        speed_ = wanted > before
                     ? js::min(wanted, before + js::max(1.5, limits_.traction(before)) * 1.15 * seconds)
                     : js::max(wanted, before - js::max(3.0, limits_.braking(before)) * 1.15 * seconds);
        const double gaining = (speed_ - before) / seconds;
        const bool braking = gaining < -1.0 || (speed_ < 0.5 && wanted < 0.5);

        // On along the plan
        const double mean = 0.5 * (before + speed_);
        const double roadBend = along(plan_.roadBends);
        const double drift = along(plan_.drift);
        const double moved = (mean * seconds) / js::hypot(js::max(0.4, 1.0 - roadBend * lateral_), drift);
        const double last = lateral_;
        const double lineHere = lineAt(s_, track_.sampleAt(s_));
        const double next = wrap(s_ + moved, track_.length());
        const TrackSample there = track_.sampleAt(next);
        const double line = lineAt(next, there);
        const double follows = last + (line - lineHere);
        const double most = js::max(1.5, js::min(6.0, mean * 0.14)) * seconds;
        const double edge = there.width * 0.65;
        lateral_ = clamp(follows + clamp(line - follows, -most, most), -edge, edge);
        const double drifted = moved > 1e-4 ? (lateral_ - last) / moved : drift;
        s_ = next;

        const auto flat = [](const Vector3& v) {
            const double size = js::hypot(v.x, v.z);
            const double by = size == 0.0 ? 1.0 : size;
            return GroundPoint{v.x / by, v.z / by};
        };
        const GroundPoint right = flat(there.binormal);
        const GroundPoint ahead = flat(there.tangent);
        const double share = js::max(0.4, 1.0 - roadBend * lateral_);
        const double slope = clamp(there.slopeSin, -0.4, 0.4);
        const double turning = -speed_ * along(plan_.bends);
        Vehicle& vehicle = car_.vehicle();
        vehicle.rideOnRails({.speed = speed_,
                             .heading = js::atan2(ahead.x * share + right.x * drifted,
                                                  ahead.z * share + right.z * drifted),
                             .slope = js::asin(slope),
                             .turning = turning},
                            seconds);
        // Flat out while it gains speed, and otherwise as much as holds it
        const double throttle =
            braking ? 0.0
            : speed_ > before + 1e-6
                ? 1.0
                : vehicle.shareOnRails(speed_, gaining, std::abs(speed_ * turning), slope);
        car_.burnOnRails(throttle, seconds);

        timer_.pass(seconds * 1000.0);
        timer_.update(s_, speed_, seconds);
    }

    const LapTimes& times() const { return timer_.times(); }

private:
    static const MeasuredLimits& paceLimits(const DrivenCar& car) {
        const std::optional<MeasuredLimits>& own = car.vehicle().car().autopilot.paceLimits;
        return own ? *own : unmeasuredLimits();
    }
    double along(const std::vector<double>& values) const {
        return alongRing(std::span<const double>(values), s_, plan_.step);
    }
    double lineAt(double s, const TrackSample& sample) const {
        const auto [low, high] = car_.autopilot().line().widest(sample);
        return clamp(alongRing(std::span<const double>(plan_.offsets), s, plan_.step), low, high);
    }

    DrivenCar& car_;
    const Track& track_;
    PlannedLimits limits_;
    DrivePlan plan_;
    LapTimer timer_;
    double s_;
    double lateral_;
    double speed_;
};

} // namespace

std::optional<FuelLap> driveFuelLap(const CarData& data, const Track& track, Ground* ground,
                                    const Walls* walls, std::shared_ptr<const AutopilotEdges> edges) {
    if (track.data().pointToPoint)
        return std::nullopt;
    DrivenCar car(data, track, ground, walls, std::move(edges));
    car.autopilotDrives = true;
    car.toFlyingStart();
    car.setRaceFuel({.needed = data.garage.mostFuel});

    OnRails rails(car, track);
    const int first = rails.times().lap;
    double waiting = 0.0;
    std::optional<double> before;
    for (double t = 0.0; t < kLongest; t += kFrame) {
        waiting += kFrame;
        int steps = 0;
        for (double left = waiting; left >= kVehicleStep; left -= kVehicleStep)
            steps++;
        waiting -= steps * kVehicleStep;
        if (steps > 0)
            rails.step(steps * kVehicleStep);
        const int laps = rails.times().lap - first;
        if (laps == 1 && !before)
            before = car.fuel();
        if (laps < 2)
            continue;
        const double seconds = rails.times().last.value_or(0.0) / 1000.0;
        if (!(seconds > 0.0) || !before || !(*before >= car.fuel()) || !(car.fuel() > 0.0))
            return std::nullopt;
        return FuelLap{.burnt = *before - car.fuel(), .seconds = seconds};
    }
    return std::nullopt;
}

double fuelLaps(int laps, std::optional<double> minutes, const FuelLap& lap) {
    if (!minutes || !(lap.seconds > 0.0) || !std::isfinite(lap.seconds))
        return js::max(1.0, laps);
    return std::floor((*minutes * 60.0) / lap.seconds) + 1.0;
}

double shareToLine(double s, double length) {
    if (!(length > 0.0))
        return 0.0;
    const double at = wrap(s, length);
    return at > length / 2.0 ? (length - at) / length : 0.0;
}

double fuelNeeded(const FuelLap& lap, double laps, double leadIn) {
    return js::max(0.0, lap.burnt) * kMargin * (js::max(0.0, laps) + js::max(0.0, leadIn) + kReserveLaps);
}

FuelLoad fuelLoad(const RaceFuel& race, const GarageData& garage, double change) {
    const double by = race.ownChange && std::isfinite(change) ? change : 0.0;
    const double mass = js::max(garage.leastFuel, js::min(garage.mostFuel, race.needed + by));
    return {.mass = mass, .spared = mass >= race.needed - 1e-9};
}

} // namespace lcd
