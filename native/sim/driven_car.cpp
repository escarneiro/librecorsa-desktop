#include "sim/driven_car.hpp"
#include "sim/speed_plan.hpp"
#include "sim/wet_tyre.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "sim/car_setup.hpp"
#include "sim/flying_start.hpp"
#include "sim/lap_ring.hpp"
#include "sim/tyre_pressure.hpp"
#include "sim/vehicle_parts.hpp"
#include "sim/wet_tyre.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

/// Air of this warmth is as dense as the circuit's height makes it (°C), and 0 °C in kelvins
constexpr double kUsualAir = 27.0;
constexpr double kFreezing = 273.15;
/// Of time that a slow frame makes up for (s)
constexpr double kMostAtOnce = 0.25;
/// The autopilot starts afresh after this long without driving (s)
constexpr double kStale = 1.0;
/// Of the steering wheel by the player's hands (degrees/s)
constexpr double kHandSpeed = 900.0;
/// Litres of fuel to kg
constexpr double kFuelDensity = 0.74;
/// The fuel burnt for each engine map
constexpr std::array<double, 5> kFuelForMap{1.04, 1.0, 0.96, 0.90, 0.85};
/// Further below the road than this the car is lost (m)
constexpr double kLost = 15.0;
/// The verdict on a car that left the track by the pit entry and came back stands for this long (s)
constexpr double kEntryVerdict = 0.25;
/// The autopilot is put back on the road after standing still for so long (s)
constexpr double kStuck = 4.0;
/// Of its braking, for `turnsGently`
constexpr double kGentle = 0.75;
/// Not when it is held slower than this (m/s)
constexpr double kCapToMove = 2.0;
/// A car placed slower than this is at rest (m/s)
constexpr double kAtRest = 0.1;
/// Looks for ground from this far above a wheel's mount (m)
constexpr double kLookFrom = 2.0;
/// Of a tyre's width, to the edges of its tread
constexpr double kTreadShare = 0.42;

constexpr Vector3 kLeft{1.0, 0.0, 0.0};
constexpr Vector3 kUp{0.0, 1.0, 0.0};
constexpr Vector3 kForward{0.0, 0.0, 1.0};

/// Both edges of the tread on the ground plane
std::array<GroundPoint, 2> treadEdges(const Vehicle& vehicle, const VehicleWheel& wheel) {
    const TyreData& tyre = vehicle.tyre(wheel.front).data;
    const double half = kTreadShare * tyre.size.width;
    const Vector3 left = rotated(kLeft, vehicle.state().orientation);
    const Vector3 forward = rotated(kForward, vehicle.state().orientation);
    const double c = js::cos(wheel.steer);
    const double s = js::sin(wheel.steer);
    double x = forward.x * c + left.x * s;
    double z = forward.z * c + left.z * s;
    const double size = std::sqrt(x * x + z * z);
    if (size < 1e-3) {
        x = -left.z;
        z = left.x;
    } else {
        x /= size;
        z /= size;
    }
    const Vector3& at = wheel.mountPlace;
    return {GroundPoint{at.x + z * half, at.z - x * half}, GroundPoint{at.x - z * half, at.z + x * half}};
}

} // namespace

namespace {

/// The kerbs count only for a car whose line takes them
std::shared_ptr<const AutopilotEdges> edgesFor(const CarData& car, const Track& track, Ground* ground,
                                               std::shared_ptr<const AutopilotEdges> known) {
    if (!ground)
        return nullptr;
    const AutopilotData& data = car.autopilot;
    if (known && (known->tall == data.tallestKerb || !(data.kerbShare > 0.0)))
        return known;
    return std::make_shared<const AutopilotEdges>(autopilotEdges(track, *ground, data.tallestKerb));
}

} // namespace

DrivenCar::DrivenCar(const CarData& car, const Track& track, Ground* ground, const Walls* walls,
                     std::shared_ptr<const AutopilotEdges> edges)
    : aids(car.semiPro), track_(track), samplesGround_(track), ground_(ground ? ground : &samplesGround_),
      vehicle_(car, *ground_, car.fitted[0]),
      edges_(edgesFor(car, track, ground, std::move(edges))),
      autopilot_(car, track, edges_ ? &*edges_ : nullptr), timer_(track), base_(car),
      contactBox_(contactBoxOf(car, car.compounds[car.fitted[0]])) {
    vehicle_.surroundings.airDensity = airDensityAt(track.data().baseAltitude);
    vehicle_.onWallImpact = [this](const WallImpact& hit) {
        wallImpacts_++;
        constexpr double kHard = 6.0;
        if (hit.speed >= kHard)
            hardWallHits_++;
        lastImpact_ = hit;
    };
    for (std::size_t i = 0; i < coldPressures_.size(); i++)
        coldPressures_[i] = vehicle_.state().wheels[i < 2 ? 0 : 2].coldPressure;
    if (car.fuelFlowForSpeed)
        fuelForSpeed_.emplace(*car.fuelFlowForSpeed);
    if (car.aero.flaps || (car.hybrid && car.hybrid->formula)) {
        vehicle_.findsLap = [this](GroundPoint where) {
            nearInStep_ = track_.project(where.x, where.z, nearInStep_).s;
            return *nearInStep_ / track_.length();
        };
        vehicle_.flapRules.lapLength = track.length();
        const bool onStraights = car.aero.flaps && car.aero.flaps->onStraights;
        const bool of2026 = car.hybrid && car.hybrid->formula && car.hybrid->formula->of2026;
        const std::vector<LapWindow> straights =
            onStraights || of2026 ? straightsOf(track) : std::vector<LapWindow>{};
        vehicle_.flapRules.setZones(track.data().drsZones,
                                    onStraights ? std::span(straights) : std::span<const LapWindow>{});
        if (of2026) {
            vehicle_.energy.circuit = std::make_shared<const EnergyCircuit>(energyCircuit(track, straights));
            vehicle_.energy.braking = std::make_shared<const BrakingAhead>(track);
        }
        if (onStraights)
            straightsTold_ = toldOfStraights(vehicle_.flapRules.windows(), track.length());
    }
    if (track.data().pitLane)
        pitLane_ = PitLane::build(*track.data().pitLane, track, track.data().pitBoxes);
    if (pitLane_)
        pitTracker_.emplace(*pitLane_);
    toGrid();
    if (ground)
        vehicle_.setWalls(walls_ = walls);
}

void DrivenCar::usePhysics(std::unique_ptr<OtherPhysics> physics) {
    if (!physics)
        return;
    vehicle_.usePhysics(std::move(physics));
    vehicle_.setGarage(chassis_, aeroPackage_);
    toGrid();
}

void DrivenCar::toGrid(std::size_t slot, bool race) {
    const double length = track_.length();
    vehicle_.setup.coldStart = coldStarts && !race && !track_.data().pointToPoint && !autopilotDrives;
    fillUp();
    vehicle_.refit();
    const std::vector<GridSlot>& grid = track_.data().grid;
    if (grid.empty()) {
        putAt(length - 12.0 - static_cast<double>(slot) * 8.0, 0.0, 0.0, false);
    } else {
        const GridSlot& at = grid[std::min(slot, grid.size() - 1)];
        put({at.position.x, at.position.z}, at.yaw, at.s, 0.0, false);
    }
    settle();
    vehicle_.setup.coldStart = false;
    vehicle_.startFromRest();
    timer_.start(place_.s, race);
}

void DrivenCar::toFlyingStart() {
    if (track_.data().pointToPoint) {
        toGrid();
        return;
    }
    fillUp();
    vehicle_.refit();
    const FlyingStart start = flyingStart(track_);
    const double s = wrap(start.s, track_.length());
    const TrackSample sample = track_.sampleAt(s);
    const OwnLine& own = autopilot_.line();
    if (!pace_)
        pace_.emplace(track_, own.line(), base_.autopilot.paceLimits);
    StartCar car;
    car.speed = js::min(75.0, 0.9 * js::min(plainSpeedAt(s), sample.brakingLimit / 3.6));
    if (start.fastest)
        car.speed = js::min(car.speed, *start.fastest);
    car.speed = js::min(car.speed, pace_->at(s));
    const ChassisData& chassis = base_.chassis;
    const Compound& tyres = base_.compounds[base_.fitted[static_cast<std::size_t>(compound_)]];
    car.footprint = {0.5 * js::max(base_.front.track + tyres.front.size.width, base_.rear.track + tyres.rear.size.width),
                     chassis.wheelbase * (1.0 - chassis.frontWeight), chassis.wheelbase * chassis.frontWeight};
    const auto [least, most] = own.road(sample);
    car.low = least;
    car.high = most;
    car.line = [&](double at) {
        const TrackSample there = track_.sampleAt(at);
        const auto [low, high] = own.road(there);
        return clamp(lineOffset(there, own.line()), js::min(0.0, low), js::max(0.0, high));
    };
    const StartPlace at = startPlace(track_, edges_ ? ground_ : nullptr, walls_, s, car);
    put(at.at, at.heading, s, car.speed, false);
    settle();
    runUpFrom_ = s;
    timer_.start(place_.s, false);
}

double DrivenCar::plainSpeedAt(double s) {
    if (plainSpeeds_.empty())
        plainSpeeds_ = autopilot_.line().plainSpeeds(track_);
    const double step = track_.length() / static_cast<double>(plainSpeeds_.size());
    const auto i = static_cast<std::size_t>(std::floor(wrap(s, track_.length()) / step));
    return static_cast<double>(plainSpeeds_[i % plainSpeeds_.size()]);
}

void DrivenCar::toRollingStart(std::size_t slot, std::size_t cars) {
    if (track_.data().pointToPoint) {
        toGrid(slot, true);
        return;
    }
    fillUp();
    vehicle_.refit();
    const RollingStart start = rollingStart(track_, std::max(cars, slot + 1));
    const double speed = rollingSpeed(track_, start, [this](double s) { return plainSpeedAt(s); });
    const double s = start.places[slot];
    const TrackSample sample = track_.sampleAt(s);
    const OwnLine& own = autopilot_.line();
    const auto [least, most] = own.road(sample);
    putAt(s,
          clamp(lineOffset(sample, own.line()) + rollingAside(slot), js::min(0.0, least), js::max(0.0, most)),
          speed, false);
    settle();
    timer_.start(place_.s, true);
}

void DrivenCar::toPlace(double s, double speed, double lateral, bool keepTyres) {
    timer_.moved();
    putAt(wrap(s, track_.length()), lateral, js::max(0.0, speed), keepTyres);
    settle();
}

LimitedPedals limitedPedals(double speed, double limit, double throttle, double brake) {
    if (!std::isfinite(limit) || limit <= 0.0)
        return {throttle, brake};
    const double v = std::isfinite(speed) ? speed : 0.0;
    const double most = js::max(0.0, js::min(1.0, (limit - v) / 1.5));
    const double over = v - limit;
    return {js::min(throttle, most), js::max(brake, over > 0.0 ? js::min(0.5, over * 0.35) : 0.0)};
}

void DrivenCar::toPitBox(std::size_t box) {
    if (!pitLane_ || pitLane_->boxes.empty())
        return;
    const PitBox& at = pitLane_->boxes[std::min(box, pitLane_->boxes.size() - 1)];
    putBack({at.x, at.z}, at.yaw, pitLane_->trackSAt(at.laneM), 0.0, true);
}

void DrivenCar::toPitLane(double laneM) {
    if (!pitLane_)
        return;
    if (laneM < pitLane_->leaveM) {
        toPlace(wrap(pitLane_->leaveTrackS - (pitLane_->leaveM - laneM), track_.length()));
        return;
    }
    const PitLanePoint at = pitLane_->pointAt(std::min(laneM, pitLane_->rejoinM));
    putBack({at.x, at.z}, std::atan2(at.tx, at.tz), pitLane_->trackSAt(laneM), 0.0, true);
}

void DrivenCar::toBackOfGrid() {
    const std::vector<GridSlot>& grid = track_.data().grid;
    if (grid.empty())
        toPlace(wrap(track_.length() - 12.0, track_.length()), 0.0, 0.0, true);
    else
        putBack({grid.back().position.x, grid.back().position.z}, grid.back().yaw, grid.back().s, 0.0, false);
}

void DrivenCar::putBack(GroundPoint where, double heading, double s, double speed, bool inPits) {
    timer_.putBack();
    put(where, heading, track_.project(where.x, where.z, s).s, speed, true);
    settle(inPits);
}

void DrivenCar::goBackTo(const Before& then) {
    timer_.goBack(then.lap, then.outLap);
    const double s = track_.project(then.where.x, then.where.z, then.s.value_or(place_.s)).s;
    put(then.where, then.heading, s, js::max(0.0, then.speed), true);
    settle(then.inPits);
}

void DrivenCar::carryInPits(GroundPoint where, double heading, double speed, double laneM, double offset) {
    if (!pitTracker_)
        return;
    carried_ = js::max(0.0, speed);
    pitTracker_->place(laneM, offset);
    vehicle_.carry(where, heading, speed);
    findPlace();
}

void DrivenCar::leavePits(GroundPoint where, double heading, double speed) {
    putBack(where, heading, place_.s, js::max(0.0, speed), false);
}


void DrivenCar::refuel(double mass) {
    fuel_ = mass;
    vehicle_.setFuel(mass);
}

void DrivenCar::fillUp() {
    runUpFrom_.reset();
    raceFuel_.reset();
    refuel(startingFuel(base_.garage, chassis_));
    vehicle_.chargeBattery();
    vehicle_.startLapEnergy();
}

void DrivenCar::setRaceFuel(const RaceFuel& race) {
    raceFuel_ = fuelLoad(race, base_.garage, chassis_[ChassisField::FuelDeltaKg]);
    refuel(raceFuel_->mass);
    // The springs are set for the load
    vehicle_.refit();
}

std::optional<FuelLap> DrivenCar::fuelLap() const {
    return driveFuelLap(base_, track_, ground_ == &samplesGround_ ? nullptr : ground_, walls_, edges_);
}

DrivenCar DrivenCar::another() const {
    return DrivenCar(base_, track_, ground_ == &samplesGround_ ? nullptr : ground_, walls_, edges_);
}

void DrivenCar::setChassis(const ChassisSetup& setup) {
    using F = ChassisField;
    const ChassisSetup s = clampedChassis(setup);
    const bool newFuel = s[F::FuelDeltaKg] != chassis_[F::FuelDeltaKg];
    chassis_ = s;
    // The spring preloads below are set for the load on board. A race's stays
    if (newFuel && !raceFuel_)
        refuel(startingFuel(base_.garage, s));
    VehicleSetup& live = vehicle_.setup;
    live.blankets = s[F::TyreBlankets] == 0.0 ? std::nullopt : std::optional(s[F::TyreBlankets] > 0.0);
    // The tyre setup's camber stays
    CarData car = withChassis(base_, s, aeroPackage_);
    car.front.camber = vehicle_.car().front.camber;
    car.rear.camber = vehicle_.car().rear.camber;
    vehicle_.changeCar(car);
    // On top of what the car's data has (`AxleData::toe`)
    live.frontToe = (car.front.usualToe + s[F::ToeFrontDeg]) * kRadians;
    live.rearToe = (car.rear.usualToe + s[F::ToeRearDeg]) * kRadians;
    // Never past the engine's whole overrun, of which a Formula 1 car's usual mode may take a share
    const double usual =
        base_.hybrid && base_.hybrid->formula ? base_.hybrid->formula->mode(EnergyMode::Race).overrun : 1.0;
    live.engineBraking = js::min(pctScale(s[F::EngineBrakingPct]), 1.0 / js::min(1.0, usual));
    live.wastegate = pctScale(s[F::TurboBoostPct]);
    live.frontDucts = js::max(0.3, 1.0 + s[F::BrakeDuctFront] * kBrakeDuctStep);
    live.rearDucts = js::max(0.3, 1.0 + s[F::BrakeDuctRear] * kBrakeDuctStep);
    live.frontDuctSteps = s[F::BrakeDuctFront];
    live.rearDuctSteps = s[F::BrakeDuctRear];
    live.radiatorSteps = s[F::RadiatorTapeSteps];
    const double ratio = base_.garage.steeringRatio;
    live.lock = (base_.chassis.steeringLock * kRadians * ratio) / (ratio + s[F::SteerRatioDelta]);
    // The mean change lifts the whole body; the difference is rake
    live.rideHeight = (s[F::RideHeightFrontMm] + s[F::RideHeightRearMm]) / 2000.0;
    // Spring preloads follow both the rates and the heights
    vehicle_.refit();
    vehicle_.setGarage(chassis_, aeroPackage_);
}

void DrivenCar::setAeroPackage(AeroPackage package) {
    aeroPackage_ = package;
    CarData car = vehicle_.car();
    turnWings(car, base_, chassis_, package);
    vehicle_.changeCar(car);
    vehicle_.setGarage(chassis_, aeroPackage_);
}

namespace {

/// A cold pressure in the sheet's terms (stated at its own temperature, to a tenth) or from them
double pressureOnSheet(const CarData& car, double ownTemperature, double pressure, bool toSheet) {
    const std::optional<double>& sheet = car.tyreLimits.pressureTemperature;
    if (!sheet)
        return pressure;
    return js::round(pressureAtTemperature(pressure, toSheet ? ownTemperature : *sheet,
                                           toSheet ? *sheet : ownTemperature) *
                     10.0) /
           10.0;
}

/// What the sheet says of a cold pressure once the car goes from one compound to another: as far from what is usual
/// as it was, by the front tyres' usual pressure for all four, as in the web version
double movedPressure(const CarData& car, CompoundSlot from, CompoundSlot to, double pressure) {
    const double before = usualColdPressure(car.compound(from).front);
    const Compound& fitted = car.compound(to);
    const double moved = usualColdPressure(fitted.front) + (pressure - before);
    const TyreSetupLimits& limits = car.tyreLimits;
    const double sheet = clamp(pressureOnSheet(car, fitted.front.pressure.coldTemperature, moved, true),
                               limits.pressure[0], limits.pressure[1]);
    return limits.pressureTemperature ? sheet : js::round(sheet * 10.0) / 10.0;
}

} // namespace

TyreSetup ownTyreSetup(const CarData& car, CompoundSlot compound) {
    const Compound& first = car.compound(CompoundSlot::Soft);
    TyreSetup out;
    for (std::size_t i = 0; i < 4; i++) {
        const double usual = usualColdPressure(i < 2 ? first.front : first.rear);
        out.pressures[i] = compound == CompoundSlot::Soft
                               ? pressureOnSheet(car, first.front.pressure.coldTemperature, usual, true)
                               : movedPressure(car, CompoundSlot::Soft, compound, usual);
    }
    out.frontCamber = car.front.camber;
    out.rearCamber = car.rear.camber;
    return out;
}

double DrivenCar::sheetPressure(double pressure, bool toSheet) const {
    return pressureOnSheet(base_, vehicle_.tyre(true).data.pressure.coldTemperature, pressure, toSheet);
}

void DrivenCar::setTyres(const TyreSetup& setup) {
    const TyreSetupLimits& limits = base_.tyreLimits;
    const auto pick = [](double value, const std::array<double, 2>& range, double now) {
        return std::isfinite(value) ? clamp(value, range[0], range[1]) : now;
    };
    for (std::size_t i = 0; i < coldPressures_.size(); i++) {
        // Kept in range as the sheet states it, and at the tyres' own temperature
        const double sheet = pick(setup.pressures[i], limits.pressure, sheetPressure(coldPressures_[i], true));
        coldPressures_[i] =
            limits.pressureTemperature ? sheetPressure(sheet, false) : js::round(sheet * 10.0) / 10.0;
    }
    CarData car = vehicle_.car();
    car.front.camber = pick(setup.frontCamber, limits.frontCamber, car.front.camber);
    car.rear.camber = pick(setup.rearCamber, limits.rearCamber, car.rear.camber);
    vehicle_.changeCar(car);
    vehicle_.setGarage(chassis_, aeroPackage_);
    for (std::size_t i = 0; i < coldPressures_.size(); i++)
        vehicle_.setColdPressure(i, coldPressures_[i]);
}

void DrivenCar::fitCompound(CompoundSlot compound) {
    vehicle_.fitTyres(base_.fitted[static_cast<std::size_t>(compound)]);
    for (std::size_t i = 0; i < coldPressures_.size(); i++) {
        coldPressures_[i] = sheetPressure(movedPressure(base_, compound_, compound, coldPressures_[i]), false);
        vehicle_.setColdPressure(i, coldPressures_[i]);
    }
    compound_ = compound;
    followWetGuide(true);
}

TyreSetup DrivenCar::tyres() const {
    TyreSetup out;
    for (std::size_t i = 0; i < coldPressures_.size(); i++)
        out.pressures[i] = sheetPressure(coldPressures_[i], true);
    out.frontCamber = vehicle_.car().front.camber;
    out.rearCamber = vehicle_.car().rear.camber;
    return out;
}

void DrivenCar::setTuner(const GarageTuner& dials) {
    tune(base_, aids, vehicle_.setup, dials, onPro);
    if (dials[static_cast<std::size_t>(TunerDial::EnergyMode)] && base_.hybrid && base_.hybrid->formula)
        energyMode_ = vehicle_.setup.energyMode;
}

namespace {

/// Steps of the brakes' share that the mode under way adds to the driver's
double stepsOfMode(const CarData& car, const VehicleSetup& setup) {
    return car.hybrid && car.hybrid->formula ? car.hybrid->formula->mode(setup.energyMode).brakeSteps : 0.0;
}

} // namespace

void tune(const CarData& car, AidLevels& aids, VehicleSetup& setup, const GarageTuner& dials, bool onPro) {
    using D = TunerDial;
    const auto at = [&dials](D dial) -> std::optional<double> {
        const std::optional<double>& value = dials[static_cast<std::size_t>(dial)];
        return value && std::isfinite(*value) ? value : std::nullopt;
    };
    const auto level = [](double value, int least, int most) {
        return static_cast<int>(clamp(js::round(value), static_cast<double>(least), static_cast<double>(most)));
    };
    if (const auto value = at(D::TractionLevel))
        aids.traction = onPro && car.pro.traction <= 0 ? 0 : level(*value, 0, 12);
    if (const auto value = at(D::TractionCutLevel))
        aids.tractionCut = level(*value, 1, 12);
    if (const auto value = at(D::TractionSlipAngleLevel))
        aids.slide = level(*value, 0, 12);
    if (const auto value = at(D::AbsLevel))
        aids.abs = onPro && car.pro.abs <= 0 ? 0 : level(*value, 0, 12);
    // Before the brakes' share, which the mode moves
    if (const auto value = at(D::EnergyMode); value && car.hybrid && car.hybrid->formula)
        setup.energyMode = energyAt(*value);
    const BrakeData& brakes = car.brakes;
    // A car braking on its rear axle alone has no bias to dial. The share wanted is kept as steps on top of the
    // car's own, as the web keeps the driver's EBB offset
    if (const auto value = at(D::BrakeBiasPct); value && brakes.frontShare >= 0.05) {
        const double wanted = clamp(clamp(*value / 100.0, 0.45, 0.88), js::min(0.3, brakes.frontShare),
                                    js::max(0.88, brakes.frontShare));
        setup.brakeShareSteps = (wanted - brakes.frontShare) / brakes.shareStep - stepsOfMode(car, setup);
    }
    // Only brakes worked by wire can move their share as the pedal goes down
    if (const auto value = at(D::BrakeMigrationPct); value && brakes.byWire)
        setup.brakeMigration = clamp(*value / 100.0, 0.0, 0.06);
    if (const auto value = at(D::EngineMap))
        setup.engineMap = level(*value, 1, 5);
    if (car.differential.dials) {
        if (const auto value = at(D::DiffEntry))
            setup.coastLock = level(*value, 1, 12);
        if (const auto value = at(D::DiffMid))
            setup.midLock = level(*value, 1, 12);
        if (const auto value = at(D::DiffExit))
            setup.powerLock = level(*value, 1, 12);
    }
    if (car.hybrid && !car.hybrid->formula) {
        if (const auto value = at(D::MotorDeployKw))
            setup.motorDrive = car.hybrid->driveDial.nearest(*value);
        if (const auto value = at(D::RegenKw))
            setup.motorCharge = car.hybrid->chargeDial.nearest(*value);
    }
}

GarageTuner DrivenCar::tuner() const {
    GarageTuner out = tunerOf(vehicle_.car(), aids, vehicle_.setup);
    // What the driver chose, not what a push or the autopilot makes of it
    if (std::optional<double>& mode = out[static_cast<std::size_t>(TunerDial::EnergyMode)])
        mode = energyOnDial(energyMode_);
    return out;
}

GarageTuner tunerOf(const CarData& car, const AidLevels& aids, const VehicleSetup& setup) {
    using D = TunerDial;
    const BrakeData& brakes = car.brakes;
    const double share =
        clamp(brakes.frontShare + brakes.shareStep * (stepsOfMode(car, setup) + setup.brakeShareSteps),
              js::min(0.3, brakes.frontShare), js::max(0.88, brakes.frontShare));
    GarageTuner out;
    const auto put = [&out](D dial, double value) { out[static_cast<std::size_t>(dial)] = value; };
    put(D::TractionLevel, aids.traction);
    put(D::TractionCutLevel, aids.tractionCut);
    if (car.electronics.slideDial)
        put(D::TractionSlipAngleLevel, aids.slide.value_or(aids.traction));
    put(D::AbsLevel, aids.abs);
    put(D::BrakeBiasPct, js::fixed(share * 100.0, 1));
    put(D::BrakeMigrationPct, js::fixed(setup.brakeMigration.value_or(brakes.migration.most) * 100.0, 1));
    put(D::EngineMap, setup.engineMap);
    if (const DifferentialData& plates = car.differential; plates.dials) {
        put(D::DiffEntry, setup.coastLock.value_or(plates.in));
        put(D::DiffMid, setup.midLock.value_or(plates.middle));
        put(D::DiffExit, setup.powerLock.value_or(plates.out));
    }
    if (const std::optional<HybridData>& hybrid = car.hybrid; hybrid && !hybrid->formula) {
        put(D::MotorDeployKw, setup.motorDrive.value_or(hybrid->driveDial.start()));
        put(D::RegenKw, setup.motorCharge.value_or(hybrid->chargeDial.start()));
    } else if (hybrid) {
        put(D::EnergyMode, energyOnDial(setup.energyMode));
    }
    return out;
}

void DrivenCar::putAt(double s, double lateral, double speed, bool keepTyres) {
    const TrackSample sample = track_.sampleAt(s);
    const Vector3& right = sample.binormal;
    const double size = orElse(js::hypot(right.x, right.z), 1.0);
    put({sample.position.x + (right.x / size) * lateral, sample.position.z + (right.z / size) * lateral},
        js::atan2(sample.tangent.x, sample.tangent.z), s, speed, keepTyres);
}

void DrivenCar::put(GroundPoint where, double heading, double s, double speed, bool keepTyres) {
    carried_.reset();
    vehicle_.endCarry();
    near_ = nearInStep_ = s;
    vehicle_.place(where, heading, speed, keepTyres);
    if (restsInNeutral && !autopilotDrives && speed <= kAtRest)
        vehicle_.state().drive.gear = 0;
    if (!keepTyres)
        for (std::size_t i = 0; i < 4; i++)
            vehicle_.setColdPressure(i, coldPressures_[i]);
}

/// Forgets what the driver did before the car was placed
void DrivenCar::settle(bool inPits) {
    assist_.reset();
    steering_ = 0.0;
    lastWheel_.reset();
    shifts_ = {};
    boost_ = 0.0;
    pushes_ = overtakes_ = overtakesByItself_ = false;
    overtake_.reset();
    overtakeLap_ = 0;
    flapWord_.reset();
    electronics_.reset(vehicle_);
    autopilot_.reset();
    along_ = 0.0;
    sideways_ = 0.0;
    chassisG_ = 1.0;
    stuck_ = 0.0;
    place_.offTrack = false;
    outside_ = false;
    entryHeld_ = entryJudged_ = false;
    entryVerdict_ = 0.0;
    wallContact_ = 0.0;
    hardWallHits_ = 0;
    lastImpact_.reset();
    pitVisit_ = placedInPits_ = inPits;
    if (pitTracker_)
        pitTracker_->reset();
    findPlace();
    timer_.standAt(place_.s);
    place_.offTrack = judgeLimits(0.0);
    timer_.look(place_.forwards, place_.offTrack && !judgedLater);
}

void DrivenCar::setWeather(const Weather& weather) {
    weather_ = weather;
    lowGrip_ = false;
    feel(*weather_);
    followWetGuide(false);
}

void DrivenCar::dry(Weather& weather, double seconds) {
    weather.sweep(place_.s, place_.lateral - lineOffset(track_.sampleAt(place_.s), drivenLine(base_)),
                  std::abs(place_.forwards), seconds);
    layRubber(weather, seconds);
    feel(weather);
}

DrivenCar::RoadPlace DrivenCar::wheelPlace(std::size_t wheel, const TrackSample& here) const {
    // A car on its side has its wheels under it, and one that is lost has them anywhere: then where they are on
    // an upright one (m², m)
    constexpr double kNearest = 0.1;
    constexpr double kFarthest = 25.0;
    const Vector3 from = vehicle_.state().wheels[wheel].mountPlace - place_.position;
    const double away = from.x * from.x + from.z * from.z;
    double ahead = (wheel < 2 ? 0.5 : -0.5) * base_.chassis.wheelbase;
    double right = (wheel % 2 == 0 ? -0.85 : 0.85) * contactBox_.halfWidth;
    if (away > kNearest && away < kFarthest) {
        ahead = from.x * here.tangent.x + from.z * here.tangent.z;
        right = from.x * here.binormal.x + from.z * here.binormal.z;
    }
    return {wrap(place_.s + ahead, track_.length()), place_.lateral + right};
}

void DrivenCar::layRubber(Weather& weather, double seconds) const {
    // m/s
    constexpr double kRolls = 1.0;
    /// Of a tyre's load, that a full slide works against
    constexpr double kWork = 0.12;
    const double speed = std::abs(place_.forwards);
    if (!(speed > kRolls))
        return;
    const TrackSample here = track_.sampleAt(place_.s);
    const double line = lineOffset(here, drivenLine(base_));
    // In the web's order: what one lays counts for the next
    for (const std::size_t i : {1U, 0U, 3U, 2U}) {
        const VehicleWheel& wheel = vehicle_.state().wheels[i];
        const RoadPlace at = wheelPlace(i, here);
        weather.rubber.lay(at.s, at.lateral - line, wheel.load * wheel.slip * speed * kWork, seconds);
    }
}

void DrivenCar::feel(const Weather& weather) {
    // Water on the line (mm) for race control to call the road slippery, and to take that back
    constexpr double kSlippery = 0.2;
    constexpr double kCleared = 0.08;
    const double onLine = weather.lineWater();
    lowGrip_ = lowGrip_ ? !(onLine < kCleared) : onLine > kSlippery;
    Surroundings& around = vehicle_.surroundings;
    around.air = weather.air();
    around.wind = weather.wind();
    // Warm air is thinner
    around.airDensity =
        airDensityAt(track_.data().baseAltitude) * ((kUsualAir + kFreezing) / (around.air + kFreezing));

    const TrackSample here = track_.sampleAt(place_.s);
    const double line = lineOffset(here, drivenLine(base_));
    around.water = weather.waterAt(place_.s, place_.lateral, line);
    around.wetness = wetness(around.water);
    around.spray = sprayIn(wake_, around.wetness);
    const double severity = vehicle_.realism.wet;
    around.road = weather.rubber.at(place_.s, place_.lateral - line, around.wetness, severity)
                      .warmth(weather.road());
    for (std::size_t i = 0; i < 4; i++) {
        const auto [s, lateral] = wheelPlace(i, here);
        const double water = weather.waterAt(s, lateral, line);
        around.waterUnder[i] =
            water > 0.0 ? water * puddleShare(s, lateral, here.banking * (180.0 / std::numbers::pi),
                                              here.slopeSin * 100.0, here.width * 0.5)
                        : 0.0;
        const double wet = around.waterUnder[i] > 0.0 ? wetness(around.waterUnder[i]) : around.wetness;
        const RoadRubber::Here under = weather.rubber.at(s, lateral - line, wet, severity);
        around.roadGrip[i] = under.grip;
        around.marbles[i] = under.marbles;
    }
}

void DrivenCar::setWake(const Wake& wake) {
    wake_ = wake;
    Surroundings& around = vehicle_.surroundings;
    around.wakeDrag = wake.drag;
    around.wakeFrontDownforce = wake.frontDownforce;
    around.wakeRearDownforce = wake.rearDownforce;
    around.spray = sprayIn(wake, around.wetness);
}

ContactBody DrivenCar::contactBody() const {
    const auto [x, z] = noseOf(vehicle_.state().orientation);
    const ChassisData& chassis = vehicle_.car().chassis;
    return {.at = {place_.position.x, place_.position.z},
            .height = place_.position.y,
            .forward = {x, z},
            .velocity = {place_.forwards * x + place_.sideways * z, place_.forwards * z - place_.sideways * x},
            .turning = -place_.turning,
            .mass = vehicle_.mass(),
            .yawInertia = (chassis.yawInertia * vehicle_.mass()) / chassis.mass,
            .box = contactBox_};
}

void DrivenCar::shove(const Shove& by) {
    if (!std::isfinite(by.move.x) || !std::isfinite(by.move.z) || !std::isfinite(by.velocity.x) ||
        !std::isfinite(by.velocity.z) || !std::isfinite(by.turning))
        return;
    VehicleState& car = vehicle_.state();
    car.position.x += by.move.x;
    car.position.z += by.move.z;
    car.velocity.x += by.velocity.x;
    car.velocity.z += by.velocity.z;
    car.turning.y += by.turning;
    findPlace();
}

void DrivenCar::followWetGuide(bool tyresChanged) {
    // At a speed of the web's
    constexpr double kSpeed = 50.0;
    const WetTraits traits = vehicle_.tyre(true).data.wet.value_or(WetTraits{});
    const double water = weather_ ? js::max(0.0, weather_->lineWater()) : 0.0;
    guideShare_.follow(water > 0.02
                           ? traits.dryGrip * wetGrip(traits, water, kSpeed, vehicle_.realism.wet, 0.0)
                           : traits.dryGrip,
                       tyresChanged);
}

GuideReading DrivenCar::guideReading() const {
    // How fast a tyre slides in a corner at the limit (m/s)
    constexpr double kSliding = 2.0;
    const Surroundings& around = vehicle_.surroundings;
    const bool wet = around.water > 0.0 || around.wetness > 0.0;
    const WetTraits traits = vehicle_.tyre(true).data.wet.value_or(WetTraits{});
    double sum = 0.0;
    for (std::size_t i = 0; i < 4; i++) {
        const VehicleWheel& wheel = vehicle_.state().wheels[i];
        double grip = wheel.conditionGrip * around.roadGrip[i] * vehicle_.damage.grip[i];
        if (wet) {
            const double water = around.waterUnder[i] > 0.0 ? around.waterUnder[i] : around.water;
            grip *= wetRubberGrip(traits, wheel.heat.meanSurface, kSliding, wheel.load,
                                  water > 0.0 ? wetness(water) : around.wetness);
        }
        sum += grip;
    }
    return {std::isfinite(sum) ? sum / 4.0 : 1.0, vehicle_.mass(), guideShare_.twentieths()};
}

void DrivenCar::drive(double seconds, const PlayerInput& input) {
    if (!std::isfinite(seconds) || seconds <= 0.0)
        return;
    vehicle_.startFrame();
    lostNow_ = false;
    waiting_ = js::min(waiting_ + seconds, kMostAtOnce);
    int steps = 0;
    for (double left = waiting_; left >= kVehicleStep; left -= kVehicleStep)
        steps++;
    waiting_ -= steps * kVehicleStep;
    const double driven = steps * kVehicleStep;
    if (weather_) {
        weather_->advance(driven);
        dry(*weather_, driven);
        followWetGuide(false);
    }

    if (autopilotDrives) {
        if (autopilotIdle_ > kStale)
            autopilot_.letGo();
        autopilotIdle_ = 0.0;
    } else {
        autopilotIdle_ += driven;
    }

    choosePower(input, driven);
    const double lapPlace = vehicle_.state().lapPlace;

    shifts_.flaps = shifts_.flaps || input.flaps;
    shifts_.up = shifts_.up || input.shiftUp;
    shifts_.down = shifts_.down || input.shiftDown;
    shifts_.neutral = shifts_.neutral || input.neutral;
    if (input.select == 1 || input.select == -1)
        shifts_.select = input.select;
    const Shifts shifts = shifts_;
    if (steps > 0)
        shifts_ = {};

    const Drivetrain& gears = vehicle_.state().drive;
    if (!heldOnGrid)
        hold_.begin();
    const bool keptOnGrid =
        heldOnGrid && (autopilotDrives || hold_.keeps(length(vehicle_.state().velocity), gears.gear != 0,
                                                      {input.throttle, input.clutch}));

    vehicle_.kickdown = autopilotKicksDown && autopilotDrives && turnsGently();
    vehicle_.setup.automaticGearbox = automaticGearbox || autopilotDrives;
    vehicle_.setup.automaticClutch =
        automaticClutch || automaticGearbox || autopilotDrives || !input.hasClutch;

    // Between two frames a steering wheel moves evenly
    const bool wheel = input.steeringWheel && input.steer.has_value();
    const std::optional<double> to =
        input.steer ? std::optional(std::isfinite(*input.steer) ? *input.steer : 0.0) : std::nullopt;
    const double from = wheel ? lastWheel_.value_or(*to) : 0.0;
    // The web's telemetry has them every frame, one too short for a step too
    if (!autopilotDrives) {
        const auto pedal = [](double value) { return std::isfinite(value) ? clamp(value, 0.0, 1.0) : 0.0; };
        pedals_ = {pedal(input.throttle), pedal(input.brake)};
    }
    for (int k = 0; k < steps; k++) {
        DriverInput now;
        bool limited = false;
        if (autopilotDrives) {
            // It holds nothing while the autopilot drives, so a hand-back starts from the centre
            assist_.reset();
            now = autopilot_.drive(vehicle_, near_, electronics_, along_, sideways_, place_.offTrack);
        } else {
            now = playerInput(input, wheel ? std::optional(from + ((*to - from) * (k + 1)) / steps) : to);
            now.neutral = shifts.neutral;
            now.select = shifts.select;
            if (heldOnGrid) {
                now.neutral = false;
                now.select = restsInNeutral && gears.gear == 0 ? 1 : 0;
            } else if (limiter && std::isfinite(*limiter) && *limiter > 0.0) {
                limited = true;
                const LimitedPedals held = limitedPedals(vehicle_.speed(), *limiter, now.throttle, now.brake);
                now.throttle = held.throttle;
                now.brake = held.brake;
                if (vehicle_.speed() >= *limiter)
                    now.ignition = 0.0;
            }
        }
        now.flaps = (now.flaps || shifts.flaps) && !heldOnGrid && !limited;
        now.shiftUp = shifts.up && !heldOnGrid;
        now.shiftDown = shifts.down && !heldOnGrid;
        if (keptOnGrid) {
            now.brake = now.clutch = 1.0;
            now.brakes = {1.0, 1.0, 1.0, 1.0};
            if (autopilotDrives) {
                now.steer = 0.0;
                now.throttle = Autopilot::revs(vehicle_, clamp(vehicle_.surroundings.wetness, 0.0, 1.0));
            }
        }
        if (autopilotDrives)
            pedals_ = {now.throttle, now.brake};
        stepOnce(now);
    }
    if (!wheel)
        lastWheel_.reset();
    else if (steps > 0)
        lastWheel_ = *to;

    if (const std::optional<FlapData>& flaps = vehicle_.car().aero.flaps; flaps && flaps->onStraights)
        if (const EnergyCircuit* circuit = vehicle_.energy.circuit.get();
            circuit != nullptr && circuit->detection)
            overtake_.pass(lapPlace, vehicle_.state().lapPlace, *circuit->detection / track_.length(),
                           *circuit->activation / track_.length(), raceAids);
    tellOfFlaps(lapPlace, vehicle_.state().lapPlace);

    timer_.pass(driven * 1000.0);
    if (recoverIfLost()) {
        lostNow_ = true;
        return;
    }
    if (autopilotDrives && autopilotRecovers && autopilot_.cap >= kCapToMove)
        recoverIfStuck(driven);
    else
        stuck_ = 0.0;
    const auto& wheels = vehicle_.state().wheels;
    place_.rolled =
        std::fmod(place_.rolled + 0.5 * (wheels[2].spin + wheels[3].spin) * driven, std::numbers::pi * 2.0);
    findPlace();
    timer_.setUndecided(entryHeld_ || (judgedLater && (undecided || place_.offTrack)));
    timer_.update(place_.s, place_.forwards, driven);
    place_.offTrack = judgeLimits(driven);
    timer_.look(place_.forwards, place_.offTrack && !judgedLater);
}

bool DrivenCar::startBoost() {
    /// J
    constexpr double kLeast = 200'000.0;
    constexpr double kLasts = 8.0;
    const std::optional<HybridData>& hybrid = vehicle_.car().hybrid;
    // Under the rules of 2026 it lasts as long as the driver wants
    if (hybrid && hybrid->formula && hybrid->formula->of2026)
        return vehicle_.canBoost();
    if (!hybrid || !(vehicle_.state().drive.battery > kLeast) || boostRests_ > 0.0)
        return false;
    boost_ = kLasts;
    return true;
}

void DrivenCar::tellOfFlaps(double from, double to) {
    const std::optional<FlapData>& flaps = vehicle_.car().aero.flaps;
    if (!flaps)
        return;
    const auto say = [this](FlapWord word) {
        word.count = ++flapWords_;
        flapWord_ = std::move(word);
    };
    if (!flaps->onStraights) {
        const std::vector<DrsZone>& zones = vehicle_.flapRules.zones;
        for (std::size_t i = 0; i < zones.size(); i++)
            if (passed(from, to, zones[i].detection))
                say({.kind = FlapWord::Kind::Zone,
                     .zone = zones[i].id,
                     .earned = (vehicle_.state().flaps.earned >> i & 1) != 0});
        return;
    }
    if (std::ranges::any_of(straightsTold_, [&](double place) { return passed(from, to, place); }))
        say({.kind = FlapWord::Kind::Straight});
    if (const EnergyCircuit* circuit = vehicle_.energy.circuit.get();
        circuit != nullptr && circuit->detection && raceAids.racing &&
        passed(from, to, *circuit->detection / track_.length()))
        say({.kind = FlapWord::Kind::Overtake, .earned = overtake_.isEarned()});
}

void DrivenCar::choosePower(const PlayerInput& input, double seconds) {
    constexpr double kRests = 4.0;
    /// Of the battery, to fight with
    constexpr double kLeast = 0.2;
    boostRests_ = js::max(0.0, boostRests_ - seconds);
    if (boost_ > 0.0 && seconds > 0.0) {
        boost_ = js::max(0.0, boost_ - seconds);
        if (boost_ == 0.0)
            boostRests_ = kRests;
    }
    const std::optional<FlapData>& flaps = vehicle_.car().aero.flaps;
    vehicle_.flapRules.lowGrip = flaps && flaps->onStraights && lowGrip_;
    const std::optional<HybridData>& hybrid = vehicle_.car().hybrid;
    if (!hybrid) {
        pushes_ = false;
        vehicle_.setup.energyMode = energyMode_;
        return;
    }
    const Drivetrain& drive = vehicle_.state().drive;
    const double charge = drive.battery / js::max(1.0, hybrid->capacity);
    if (hybrid->formula && hybrid->formula->of2026) {
        chooseEnergy(input, charge);
        return;
    }
    const bool can = drive.battery > 0.0 || drive.turboMotor > 0.0;
    pushes_ = (input.push || boost_ > 0.0) && can;
    EnergyMode mode = pushes_ ? EnergyMode::Push : energyMode_;
    if (autopilotDrives && batteryUse) {
        const bool attacks = *batteryUse == BatteryUse::Attacks && charge > kLeast;
        if (const std::vector<double>& steps = hybrid->driveDial.steps; !steps.empty())
            vehicle_.setup.motorDrive = attacks                            ? steps.back()
                                        : *batteryUse == BatteryUse::Saves ? steps.front()
                                                                           : steps[(steps.size() - 1) / 2];
        else if (!pushes_ && attacks && can)
            mode = EnergyMode::Push;
        else if (!pushes_ && *batteryUse == BatteryUse::Saves)
            mode = EnergyMode::Charge;
    }
    vehicle_.setup.energyMode = mode;
}

void DrivenCar::chooseEnergy(const PlayerInput& input, double charge) {
    /// Of overtaking's power, where it comes on by itself
    constexpr double kByItself = 0.75;
    constexpr double kFlatOut = 0.98;
    const double throttle = std::isfinite(input.throttle) ? clamp(input.throttle, 0.0, 1.0) : 0.0;
    const std::optional<FlapData>& flaps = vehicle_.car().aero.flaps;
    const bool rules = flaps && flaps->onStraights;
    const bool racing = raceAids.racing;
    const bool slippery = rules && lowGrip_;
    const VehicleState& car = vehicle_.state();
    EnergyOrders& orders = vehicle_.energy;
    const double s = car.lapPlace * track_.length();
    const bool worthIt = orders.circuit && std::isfinite(s) &&
                         std::ranges::any_of(orders.circuit->overtaking,
                                             [s](const LapStretch& where) { return isIn(where, s); });
    const bool may = !rules || overtake_.mayBeUsed(raceAids);
    const bool mayRace = rules && racing && may && !slippery;
    const bool pilotOvertakes = autopilotDrives && mayRace && worthIt;

    // A good driver spends what the battery has to spare on the straights, and everybody in a fight
    const bool attacks = batteryUse == BatteryUse::Attacks;
    const double mastery = clamp((autopilot_.skill - 70.0) / 30.0, 0.0, 1.0);
    if (autopilotDrives && rules && racing && !slippery && batteryUse != BatteryUse::Saves &&
        (mastery > 0.15 || attacks) && vehicle_.canBoost()) {
        constexpr double kLeast = 0.22;
        const double from = attacks ? 0.42 : 0.58 - 0.14 * mastery;
        const double speed = vehicle_.speed();
        const bool straight = autopilot_.throttle() > 0.92 && std::abs(steering_) < 0.14 && speed > 30.0 &&
                              speed < 95.0 && autopilot_.cap > speed + 5.0;
        if (!spends_ && straight && charge >= from)
            spends_ = true;
        else if (spends_ && (!straight || charge < kLeast))
            spends_ = false;
    } else {
        spends_ = false;
    }

    // Each lap the driver chooses anew
    if (overtake_.laps() != overtakeLap_) {
        overtakeLap_ = overtake_.laps();
        overtakes_ = false;
    }
    if (input.overtake && racing && may && !slippery)
        overtakes_ = !overtakes_;
    if (!may || slippery)
        overtakes_ = false;
    overtakesByItself_ =
        mayRace && !overtakes_ && !autopilotDrives && automaticOvertake && worthIt && throttle >= kFlatOut;

    orders.moreCharge =
        rules && !slippery && overtake_.chargesMore(raceAids) ? EnergyLimits::kOvertakeCharge : 0.0;
    orders.session = racing        ? EnergySession::Race
                     : againstTime ? EnergySession::TimeTrial
                                   : EnergySession::Practice;
    orders.runUpFrom = timer_.times().outLap ? runUpFrom_ : std::nullopt;
    orders.lowGrip = slippery;
    orders.boosts = (input.push || pilotOvertakes || spends_) && vehicle_.canBoost();
    const bool overtaking = overtakes_ || pilotOvertakes || overtakesByItself_;
    orders.overtakes = rules && !slippery && (!racing || overtaking);
    orders.overtakeShare = overtakesByItself_ ? kByItself : 1.0;
    pushes_ = orders.boosts || (racing && overtaking);
    constexpr double kNearlyEmpty = 0.35;
    vehicle_.setup.energyMode = !(autopilotDrives && batteryUse == BatteryUse::Saves) ? energyMode_
                                : charge <= kNearlyEmpty ? EnergyMode::Charge
                                                         : EnergyMode::LiftAndCoast;
}

DriverInput DrivenCar::playerInput(const PlayerInput& input, std::optional<double> direct) {
    DriverInput out;
    const auto pedal = [](double value) { return std::isfinite(value) ? clamp(value, 0.0, 1.0) : 0.0; };
    out.throttle = pedal(input.throttle);
    out.brake = pedal(input.brake);
    out.clutch = pedal(input.clutch);
    out.handbrake = pedal(input.handbrake);
    const SteeringInput steering{direct, input.stick, input.keys, input.brake};
    const double wanted = clamp(
        assist_.steer(steering, stickAssist, [this](double brake) { return assisted(brake); }, kVehicleStep), -1.0,
        1.0);
    if (input.steeringWheel && assist_.source() == SteeringAssist::Source::Direct) {
        out.steer = wanted;
    } else {
        const ChassisData& chassis = vehicle_.car().chassis;
        const double most = (kHandSpeed / (chassis.steeringLock * chassis.steeringRatio)) * kVehicleStep;
        out.steer = steering_ + clamp(wanted - steering_, -most, most);
    }
    electronics_.apply(out, vehicle_, {.levels = aids}, along_, sideways_);
    return out;
}

AssistedCar DrivenCar::assisted(double brake) const {
    const VehicleState& car = vehicle_.state();
    std::array<WheelSlip, 4> slips;
    for (std::size_t i = 0; i < 4; i++) {
        const VehicleWheel& w = car.wheels[i];
        slips[i] = {.load = w.grounded ? w.load : 0.0,
                    .angle = w.slipAngle,
                    .combined = w.slip,
                    .ratio = w.slipRatio,
                    .onRoad = w.ground.surface == Surface::Road || w.ground.surface == Surface::PitLane};
    }
    const WetTraits traits = vehicle_.tyre(true).data.wet.value_or(WetTraits{});
    const double water = vehicle_.surroundings.water;
    const double wetGripNow =
        traits.dryGrip * (water > 0.0 ? wetGrip(traits, water, vehicle_.speed(), vehicle_.realism.wet,
                                                0.5 * (car.wheels[0].wear.mean + car.wheels[1].wear.mean))
                                      : 1.0);
    const CarData& data = vehicle_.car();
    const double left = car.wheels[0].steeringFlex;
    const double right = car.wheels[1].steeringFlex;
    return {
        .forwards = dot(car.velocity, rotated(kForward, car.orientation)),
        .sideways = dot(car.velocity, rotated(kLeft, car.orientation)),
        .turning = -dot(car.turning, rotated(kUp, car.orientation)),
        .toFront = data.chassis.wheelbase * (1.0 - data.chassis.frontWeight),
        .toRear = data.chassis.wheelbase * data.chassis.frontWeight,
        .wheelbase = data.chassis.wheelbase,
        .lock = vehicle_.lock(),
        .frontPeak = frontPeakSlip(vehicle_),
        .brake = brake,
        .mostSideways = data.assistGrip * wetGripNow * (kGravity + car.air.downforce / vehicle_.mass()),
        .slip = carSlip(slips),
        // The less bent of the two
        .frontFlex = -(std::abs(left) < std::abs(right) ? left : right),
        .keyboard = data.keyboardSteer,
    };
}

void DrivenCar::stepOnce(DriverInput input) {
    if (ranDry() && !(autopilotDrives && !autopilotRecovers) && !(raceFuel_ && raceFuel_->spared))
        input.ignition = 0.0;
    steering_ = std::isfinite(input.steer) ? input.steer : 0.0;
    const Vector3 before = vehicle_.state().velocity;
    vehicle_.step(input);
    if (onStep)
        onStep(input);
    const VehicleState& now = vehicle_.state();
    // Standing against one is no contact (m/s)
    constexpr double kScrapes = 2.0;
    if (now.walls.inStep && length(now.velocity) > kScrapes)
        wallContact_ += kVehicleStep;
    const Vector3 gained = now.velocity - before;
    along_ = dot(gained, rotated(kForward, now.orientation)) / kVehicleStep;
    sideways_ = dot(gained, rotated(kLeft, now.orientation)) / kVehicleStep;
    // Without the tyres' and springs' chatter (the web's sim/chassis-g.ts)
    constexpr double kChatterTime = 1.0 / (2.0 * std::numbers::pi * 20.0);
    const Vector3 up = rotated({0.0, 1.0, 0.0}, now.orientation);
    const double upG = (dot(gained, up) / kVehicleStep + kGravity * up.y) / kGravity;
    if (std::isfinite(upG))
        chassisG_ += (upG - chassisG_) * (1.0 - js::exp(-kVehicleStep / kChatterTime));
    if (burns())
        burnFuel(checked(input).throttle);
}

void DrivenCar::burn(double mass) {
    if (!(mass > 0.0))
        return;
    fuel_ = js::max(0.0, fuel_ - mass);
    vehicle_.setFuel(fuel_);
}

void DrivenCar::burnFuel(double throttle) {
    if (const std::optional<FuelByWork>& byWork = vehicle_.car().fuelByWork; byWork && fuel_ > 0.0) {
        const Drivetrain& drive = vehicle_.state().drive;
        if (!drive.stall.stalled && !drive.electric &&
            vehicle_.engineRpm() > 0.5 * vehicle_.car().engine.idle)
            burn(js::max(byWork->idling, drive.enginePower / (byWork->efficiency * byWork->heat * 1e6)) *
                 kVehicleStep);
        return;
    }
    if (!(throttle > 0.01) || !(fuel_ > 0.0))
        return;
    fuel_ = js::max(0.0, fuel_ - fuelFlow() * kFuelForMap[engineMap()] * throttle * kVehicleStep);
    vehicle_.setFuel(fuel_);
}

double DrivenCar::fuelFlow() const {
    const CarData& car = vehicle_.car();
    return car.fuelPerSpeed ? (vehicle_.engineRpm() / 1000.0) * *car.fuelPerSpeed * kFuelDensity
           : fuelForSpeed_  ? fuelForSpeed_->at(vehicle_.engineRpm())
                            : car.fuelFlow;
}

std::size_t DrivenCar::engineMap() const {
    return static_cast<std::size_t>(std::clamp(vehicle_.setup.engineMap, 1, 5) - 1);
}

void DrivenCar::burnOnRails(double throttle, double seconds) {
    if (const std::optional<FuelByWork>& byWork = vehicle_.car().fuelByWork; byWork && fuel_ > 0.0) {
        burn(base_.fuelOnRails *
             js::max(byWork->idling,
                     vehicle_.powerOnRails(throttle) / (byWork->efficiency * byWork->heat * 1e6)) *
             seconds);
        return;
    }
    if (!(throttle > 0.01) || !(fuel_ > 0.0))
        return;
    fuel_ = js::max(0.0, fuel_ - base_.fuelOnRails * fuelFlow() * kFuelForMap[engineMap()] * throttle * seconds);
    vehicle_.setFuel(fuel_);
}

/// Enough to change down on the throttle
bool DrivenCar::turnsGently() const {
    return std::abs(sideways_) <= kGentle * autopilot_.line().brakes(vehicle_.speed());
}

/// Back on the road when the physics has failed or the car has fallen off the world
bool DrivenCar::recoverIfLost() {
    const double s = std::isfinite(place_.s) ? place_.s : 0.0;
    if (vehicle_.isSane() && vehicle_.state().position.y > track_.sampleAt(s).position.y - kLost)
        return false;
    toPlace(s, 0.0, 0.0, true);
    return true;
}

void DrivenCar::recoverIfStuck(double seconds) {
    stuck_ = vehicle_.speed() < 2.0 ? stuck_ + seconds : 0.0;
    if (stuck_ < kStuck)
        return;
    const TrackSample ahead = track_.sampleAt(place_.s + 20.0);
    toPlace(ahead.s, js::min(25.0, ahead.plannedSpeed / 3.6), lineOffset(ahead, autopilot_.line().line()),
            true);
}

void DrivenCar::findPlace() {
    electronics_.steering = steering_;
    const VehicleState& car = vehicle_.state();
    const Vector3 up = rotated(kUp, car.orientation);
    place_.position = car.position + up * -vehicle_.car().chassis.gravityHeight;
    const Track::Projection on = track_.project(place_.position.x, place_.position.z, near_);
    near_ = on.s;
    place_.s = on.s;
    place_.lateral = on.lateral;
    place_.forwards = dot(car.velocity, rotated(kForward, car.orientation));
    place_.sideways = dot(car.velocity, rotated(kLeft, car.orientation));
    place_.turning = -dot(car.turning, up);
    followPitLane(on.sample.width);
}

void DrivenCar::followPitLane(double roadWidth) {
    if (!pitTracker_)
        return;
    const double offRoad = std::abs(place_.lateral) - roadWidth / 2.0;
    const bool placed = std::exchange(placedInPits_, false);
    if (!carried_ && (pitTracker_->spot() || (offRoad > 0.5 && (placed || pitLane_->nearEntry(place_.s)))))
        pitTracker_->update(place_.position.x, place_.position.z, offRoad, place_.s, placed);
    place_.pit = pitTracker_->spot();
    if (place_.pit) {
        // So a lane that skips a corner neither jumps the clock nor looks like a cut. It may be the shorter way
        // round, so the lap doesn't count
        place_.s = place_.pit->trackS;
        timer_.spoil();
    }
}

/// A car is within the limits with any part of any tyre. In the air it is where it was.
bool DrivenCar::outsideLimits() {
    const auto& wheels = vehicle_.state().wheels;
    bool anyDown = false;
    bool anyUp = false;
    for (const VehicleWheel& wheel : wheels) {
        (wheel.grounded ? anyDown : anyUp) = true;
        if (wheel.grounded && wheel.ground.traits.onTrack)
            return false;
    }
    if (!anyDown)
        return outside_;
    if (anyUp)
        for (const VehicleWheel& wheel : wheels) {
            if (wheel.grounded)
                continue;
            GroundHit hit = wheel.ground;
            ground_->at({wheel.mountPlace.x, wheel.mountPlace.z}, wheel.mountPlace.y + kLookFrom, hit);
            if (hit.traits.onTrack)
                return false;
        }
    for (const VehicleWheel& wheel : wheels) {
        if (!wheel.grounded)
            continue;
        for (const GroundPoint& edge : treadEdges(vehicle_, wheel)) {
            GroundHit hit;
            if (ground_->at(edge, wheel.mountPlace.y + kLookFrom, hit) && hit.traits.onTrack)
                return false;
        }
    }
    return true;
}

/// Every wheel is on the pit lane's surface, or on the run-off between it and the lap
bool DrivenCar::onPitRoad() const {
    bool anyDown = false;
    for (const VehicleWheel& wheel : vehicle_.state().wheels) {
        if (!wheel.grounded)
            return false;
        anyDown = true;
        if (wheel.ground.surface != Surface::PitLane && !wheel.ground.pitMargin)
            return false;
    }
    return anyDown;
}

bool DrivenCar::judgeLimits(double seconds) {
    // The verdict put off belongs to the lap it was on
    if (std::exchange(judgedLap_, timer_.times().lap) != timer_.times().lap)
        entryJudged_ = false;
    outside_ = outsideLimits();
    const bool inLane = place_.pit.has_value();
    if (inLane)
        pitVisit_ = true;
    else if (!outside_)
        pitVisit_ = false;
    bool off = outside_ && !inLane && !(pitVisit_ && onPitRoad());
    if (entryVerdict_ > 0.0) {
        entryVerdict_ = js::max(0.0, entryVerdict_ - seconds);
        off = true;
    }
    if (judgedLater)
        entryHeld_ = false;
    if (!pitLane_ || judgedLater)
        return off;
    if (off && !entryJudged_ &&
        pitLane_->onEntryRoad(place_.position.x, place_.position.z, place_.s, place_.lateral)) {
        entryHeld_ = true;
        return false;
    }
    if (std::exchange(entryHeld_, false) && !inLane && !outside_) {
        // Back on the track without going in: it counts after all
        entryVerdict_ = kEntryVerdict;
        entryJudged_ = true;
        return true;
    }
    return off;
}

} // namespace lcd
