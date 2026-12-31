#include "sim/drive_force.hpp"

#include "core/jsmath.hpp"
#include "sim/car_pose.hpp"
#include "sim/kerb_hits.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// A tyre that carries less is over a kerb, not on it (N)
constexpr double kOnKerbLoad = 150.0;

} // namespace

FfbTelemetry ffbTelemetry(const DrivenCar& car, double throttle) {
    const Vehicle& vehicle = car.vehicle();
    const VehicleState& state = vehicle.state();
    FfbTelemetry out;
    // The vehicle's has the steering's sign, + to the left. A car put back after its step has the mean of its
    // settling, and no movement to feel.
    const bool placed = vehicle.placedSinceStep();
    out.torque = -(placed ? state.steering.settled : state.steering.mean);
    const AirForces& air = state.air;
    // Through the balance, as the web version's telemetry has it
    const double balance = air.downforce > 1.0 ? (100.0 * air.frontDownforce) / air.downforce : 0.0;
    out.frontDownforce = (air.downforce * balance) / 100.0;
    out.speedKmh = js::max(0.0, car.place().forwards * 3.6);
    out.longitudinalG = placed ? 0.0 : state.longitudinalG;
    out.lateralG = placed ? 0.0 : -state.lateralG;
    if (car.lastImpact())
        out.wallImpactAt = static_cast<double>(car.wallImpacts());
    out.wallContact = state.walls.inStep;
    const double frontRest = vehicle.restingLoad(true);
    for (std::size_t i = 0; i < kWheels; i++) {
        const VehicleWheel& wheel = state.wheels[i];
        out.loads[i] = js::round(wheel.load);
        out.slips[i] = {.load = out.loads[i],
                        .angle = (wheel.slipAngle * kDegrees) / kDegrees,
                        .combined = wheel.slip,
                        .ratio = wheel.slipRatio,
                        .onRoad = true};
        const std::size_t side = wheel.left ? 0 : 1;
        out.kerbHitRates[side] = js::max(out.kerbHitRates[side], wheel.kerb.rate);
        if (wheel.front) {
            out.frontKerbHits[side] = kerbFeel(wheel.kerb, frontRest);
            out.frontOnKerb =
                out.frontOnKerb || (wheel.load > kOnKerbLoad && (wheel.ground.surface == Surface::Kerb ||
                                                                 wheel.ground.surface == Surface::Sausage));
            out.frontOnGrass = out.frontOnGrass || wheel.ground.surface == Surface::Grass;
        }
    }
    out.absActive = car.electronics().brakes() < 0.98;
    out.tractionControlActive = car.electronics().traction() < 0.98;
    out.throttle = throttle;
    out.rpm = js::round(vehicle.engineRpm());
    out.gear = state.drive.gear;
    out.shiftRpm = vehicle.car().revLights[1];
    return out;
}

void RimPath::add(double degrees, double at) {
    if (newest_ && at <= newestAt_) {
        newest_ = degrees;
        return;
    }
    before_ = newest_;
    beforeAt_ = newestAt_;
    newest_ = degrees;
    newestAt_ = at;
}

std::optional<double> RimPath::at(double moment) const {
    if (!newest_ || !before_)
        return newest_;
    // From the reading before to the newest, over as long as the newest took to come
    const double share = std::clamp((moment - newestAt_) / (newestAt_ - beforeAt_), 0.0, 1.0);
    return *before_ + (*newest_ - *before_) * share;
}

void RimPath::reset() {
    before_.reset();
    newest_.reset();
}

FfbShaped DriveForce::step(const DrivenCar& car, double throttle, std::optional<double> rim, double carLock) {
    FfbTelemetry telemetry = ffbTelemetry(car, throttle);
    // The newest part's once the car was put back after its step, as no step has given one
    sample_ = car.vehicle().placedSinceStep() ? -car.vehicle().state().steering.now : telemetry.torque;
    telemetry.samples = {&sample_, 1};
    const FfbShaped out = shaper_.shape(telemetry, settings, kVehicleStep, rim, carLock);
    measure(out);
    return out;
}

void DriveForce::measure(const FfbShaped& force) {
    if (std::exchange(downforceComp_, settings.downforceComp) != settings.downforceComp)
        meter_.forget();
    const auto stronger = [](double a, double b) { return std::abs(b) > std::abs(a) ? b : a; };
    strongest_ = stronger(strongest_, force.force);
    strongestShaped_ = stronger(strongestShaped_, force.shaped);
    if (++measured_ < kMeterSteps)
        return;
    constexpr double kSeconds = kMeterSteps * kVehicleStep;
    meterMs_ += kSeconds * 1000.0;
    meter_.add(strongest_, strongestShaped_, settings.gain, settings.curve, kSeconds, meterMs_);
    measured_ = 0;
    strongest_ = 0.0;
    strongestShaped_ = 0.0;
}

void DriveForce::resetMeter() {
    meter_.reset();
    measured_ = 0;
    strongest_ = 0.0;
    strongestShaped_ = 0.0;
}

void DriveForce::reset() {
    shaper_.reset();
}

} // namespace lcd
