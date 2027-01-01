#include "v4/world/world.hpp"

#include "core/exact_math.hpp"
#include "sim/ground.hpp"
#include "v4/calibration.hpp"
#include "v4/rust.hpp"
#include "v4/world/ai_js.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace lcd::v4 {

namespace {

/// The vehicle's wheel (LF, RF, LR, RR) in each place of the road's order (FR, FL, RR, RL)
constexpr std::array<std::size_t, 4> kEvolutionWheels{1, 0, 3, 2};
/// A V4 car lays no rubber slower than this (m/s)
constexpr double kRollingMs = 1.0;

std::size_t gridPlace(std::size_t carIdx) {
    if (carIdx >= kMaxGridCars)
        throw std::runtime_error("car index " + std::to_string(carIdx) + " is not a grid place");
    return carIdx;
}

/// The code of grid place `idx`: `YOU` for 0, `A01`... for the others
std::string carCodeOf(std::size_t idx) {
    if (idx == 0)
        return "YOU";
    std::string c = "A00";
    c[1] = static_cast<char>('0' + idx / 10 % 10);
    c[2] = static_cast<char>('0' + idx % 10);
    return c;
}

/// `contact_box_of_vehicle`: the box round the car's barrier probes, where it has a body plan
ContactBox contactBoxOfVehicle(const VehiclePhysics& v) {
    const auto& plan = v.config.chassis.bodyPlan;
    if (!plan || plan->empty() || v.wallProbePoints.empty())
        return defaultContactBox();
    double halfWidth = 0.0;
    double front = -std::numeric_limits<double>::infinity();
    double rear = std::numeric_limits<double>::infinity();
    for (const Vec3& p : v.wallProbePoints) {
        halfWidth = js::max(halfWidth, std::abs(p.x));
        front = js::max(front, p.z);
        rear = js::min(rear, p.z);
    }
    const double hl = 0.5 * (front - rear);
    const double ca = 0.5 * (front + rear);
    return ContactBox{hl, halfWidth, ca, jsHypot(hl + std::abs(ca), halfWidth)};
}

double wheelSlidingPowerW(const WheelState& w, double speed) {
    const double p = std::abs(w.fx * w.slipRatio) * speed + std::abs(w.fy * w.slipAngleRad) * speed;
    return std::isfinite(p) ? p : 0.0;
}

/// lc-ai's `share_of_best`: the share of its grip a V4 tyre has where the road samples `grip` this wet
double shareOfBest(double grip, double wet) {
    return js::min(1.0, grip / bestGrip(wet));
}

void intoEvolution(const RoadSample& r, TrackEvolutionSample& out) {
    out.gripMultiplier = r.grip;
    out.marbleLevel = r.marbles;
    out.rubberLevel = r.rubber;
    out.trackTempC = r.temperature;
    out.trackSurfaceTempC = r.temperature;
    out.grooveWetPenalty = r.grooveWetPenalty;
}

} // namespace

void projectWheelsToTrackSLat(double carS, double carLat, double trackLengthM, std::array<double, 2> carPos,
                              std::array<double, 2> tangent, std::array<double, 2> binormal,
                              const std::array<std::optional<std::array<double, 2>>, 4>& wheels,
                              double wheelbaseM, double fallbackHalfTrackM, std::array<double, 4>& outS,
                              std::array<double, 4>& outLat) {
    const double l = trackLengthM > 1.0 ? trackLengthM : 1000.0;
    const double halfWb = (std::isfinite(wheelbaseM) && wheelbaseM > 0.5 ? wheelbaseM : 3.3) * 0.5;
    const double halfTrk =
        std::isfinite(fallbackHalfTrackM) && fallbackHalfTrackM > 0.3 ? fallbackHalfTrackM : 0.78;
    const auto [tx, tz] = tangent;
    const auto [bx, bz] = binormal;
    const auto [cx, cz] = carPos;
    for (std::size_t w = 0; w < 4; w++) {
        double ds = w < 2 ? halfWb : -halfWb;
        double dLat = w % 2 == 0 ? halfTrk : -halfTrk;
        if (wheels[w] && std::isfinite((*wheels[w])[0] + (*wheels[w])[1]) && std::isfinite(cx + cz)) {
            const double dx = (*wheels[w])[0] - cx;
            const double dz = (*wheels[w])[1] - cz;
            const double dSq = dx * dx + dz * dz;
            if (dSq > 0.1 && dSq < 25.0) {
                ds = dx * tx + dz * tz;
                dLat = dx * bx + dz * bz;
            }
        }
        const double rawS = carS + ds;
        outS[w] = std::fmod(std::fmod(rawS, l) + l, l);
        outLat[w] = carLat + dLat;
    }
}

AeroWakeState v4AeroWake(const WakeSampleV4& w) {
    const double front = w.frontDownforceMultiplier;
    const double rear = w.rearDownforceMultiplier;
    AeroWakeState a;
    a.dragMultiplier = w.dragMultiplier;
    a.frontDownforceMultiplier = front;
    a.rearDownforceMultiplier = rear;
    a.totalDownforceMultiplier = 0.46 * front + 0.54 * rear;
    a.copFrontShiftPct = -100.0 * ((1.0 - front) - (1.0 - rear)) * 0.25;
    a.wakeIntensity = w.wakeIntensity;
    a.sprayIntensity = w.sprayIntensity;
    return a;
}

double slidingPowerW(const VehiclePhysics& v) {
    const double speed = v.speedMs();
    double p = 0.0;
    for (const WheelState& w : v.wheels)
        p += std::abs(w.fx * w.slipRatio) * speed + std::abs(w.fy * w.slipAngleRad) * speed;
    return std::isfinite(p) ? p : 0.0;
}

// ---- a car's slot

CarSlot::CarSlot(VehiclePhysics v, const std::string& code, bool ai, DamageLevel level)
    : vehicle(std::move(v)), contactBox(contactBoxOfVehicle(vehicle)),
      damage(level, contactBox.halfLengthM, contactBox.halfWidthM, Mulberry32(damageSeed(code)),
             contactBox.centreAheadM),
      aiLite(ai) {
    if (ai)
        control.emplace();
    for (std::size_t i = 0; i < carCode.size() && i < code.size(); i++)
        carCode[i] = code[i];
    sanePose = {vehicle.position.x, vehicle.position.y, vehicle.position.z, vehicle.ez.x, vehicle.ez.z};
}

namespace {

/// The road's own yaw rate at this speed, or the driven line's when the car's slide reads closer to it
double bendYawRate(double yawRate, double vx, const RoadFrame& road) {
    const double onRoad = vx * road.curvature;
    if (road.lineCurvature && std::abs(yawRate - vx * *road.lineCurvature) < std::abs(yawRate - onRoad))
        return vx * *road.lineCurvature;
    return onRoad;
}

AiControlCarState controlStateOf(const VehiclePhysics& v, const RoadFrame& road, double steer) {
    const ObbCarState s = ObbCarState::of(v);
    const double heading =
        exact::atan2(2.0 * (s.qx * s.qz + s.qw * s.qy), 1.0 - 2.0 * (s.qx * s.qx + s.qy * s.qy));
    const double err = heading - road.headingRad;
    AiControlCarState out;
    out.vxMs = s.vxMs;
    out.vyMs = s.vyMs;
    out.yawRateRadS = s.yawRateRadS;
    out.roadYawRateRadS = bendYawRate(s.yawRateRadS, s.vxMs, road);
    out.headingErrRad = exact::atan2(exact::sin(err), exact::cos(err));
    out.lateralM = road.lateralM;
    out.steer = steer;
    out.throttle = v.telemetry.throttle;
    out.brake = v.telemetry.brake;
    out.v4 = true;
    return out;
}

} // namespace

AiControlCarState CarSlot::controlState() const {
    return controlStateOf(vehicle, road, lastSteer);
}

std::string CarSlot::code() const {
    std::size_t n = 0;
    while (n < carCode.size() && carCode[n] != 0)
        n++;
    return std::string(carCode.data(), n);
}

void CarSlot::setWake(std::optional<AeroWakeState> w) {
    wake = w;
    std::optional<CarDamageEffects> e;
    if (!damage.pristine())
        e = damage.effects();
    vehicle.setAeroWakeState(withDamageWake(w, e ? &*e : nullptr), w ? w->dragMultiplier : 1.0,
                             e ? e->dragMult : 1.0);
}

void CarSlot::applyDamageEffects(const CarDamageEffects& e) {
    VehiclePhysics& v = vehicle;
    const auto [grip, toe] = vehicleWheelEffects(e);
    v.damageGrip = grip;
    v.damageToeRad = toe;
    v.damagePowerMult = e.powerMult;
    v.radiatorBlock = e.radiatorBlock;
    v.setAeroWakeState(withDamageWake(wake, &e), wake ? wake->dragMultiplier : 1.0, e.dragMult);
}

void CarSlot::repair() {
    damage.reset();
    vehicle.damageGrip = {1.0, 1.0, 1.0, 1.0};
    vehicle.damageToeRad = {};
    vehicle.damagePowerMult = 1.0;
    vehicle.radiatorBlock = 0.0;
    setWake(wake);
    if (retired && !vehicle.engineHealth.failed) {
        retired = false;
        if (control)
            control->reset();
    }
}

bool CarSlot::recoverIfLost(const VehicleEnv& env) {
    const VehiclePhysics& v = vehicle;
    const bool sane = v.stateIsSane();
    // Below where it last touched the ground (there is no AI track yet to read the road's height from)
    const double floorY = sanePose[1];
    const bool fell = sane && v.position.y < floorY - kLostBelowTrackM;
    if (sane && !fell) {
        bool all = true;
        for (const WheelState& w : v.wheels)
            all = all && w.grounded;
        if (all)
            sanePose = {v.position.x, v.position.y, v.position.z, v.ez.x, v.ez.z};
        return false;
    }
    const double x = sanePose[0];
    const double z = sanePose[2];
    const double yaw = exact::atan2(sanePose[3], sanePose[4]);
    vehicle.reset(x, z, yaw, 0.0, true, *env.ground, env.walls);
    // Where it was put is where it next falls from
    sanePose = {vehicle.position.x, vehicle.position.y, vehicle.position.z, vehicle.ez.x, vehicle.ez.z};
    if (control)
        control->reset();
    if (aids)
        aids->reset(vehicle);
    lastSteer = 0.0;
    wallHit.reset();
    trackLimits = TrackLimitLatch{};
    recoveries++;
    return true;
}

void CarSlot::observeTrackLimits(Ground& ground) {
    const VehiclePhysics& v = vehicle;
    std::uint8_t mask = 0;
    unsigned pitlaneWheels = 0;
    GroundHit hit;
    std::array<double, 4> edges{};
    for (std::size_t i = 0; i < 4; i++) {
        const WheelState& w = v.wheels[i];
        const double probeY = w.hardpointWorld.y + 2.0;
        GroundHit centre = w.ground;
        if (!w.grounded && ground.at({w.hardpointWorld.x, w.hardpointWorld.z}, probeY, hit))
            centre = hit;
        if (centre.surface == Surface::PitLane)
            pitlaneWheels++;
        if (centre.traits.onTrack)
            continue;
        // A tyre is off only once its whole tread is past the track's edge
        v.treadEdgesXz(i, edges);
        const bool edge0 = ground.at({edges[0], edges[1]}, probeY, hit) && hit.traits.onTrack;
        const bool edge1 = !edge0 && ground.at({edges[2], edges[3]}, probeY, hit) && hit.traits.onTrack;
        if (edge0 || edge1)
            continue;
        mask = static_cast<std::uint8_t>(mask | (1u << i));
        // (how far past the edge needs the AI track's widths: 14.8.4)
    }
    const bool inPit = pitlaneWheels >= 2 || energy.control.pitLane;
    trackLimits.wheelOffMask = static_cast<std::uint8_t>(trackLimits.wheelOffMask | mask);
    trackLimits.allFourOff = trackLimits.allFourOff || (mask == 0x0f && !inPit);
}

// ---- the world

World::World(std::shared_ptr<Ground> ground, std::shared_ptr<const WallQuery> walls)
    : ground_(std::move(ground)), walls_(std::move(walls)) {
    damageLevels_.fill(DamageLevel::Reduced);
}

std::pair<bool, bool> World::PairTouch::touch(std::uint64_t step, double impactMs) {
    if (last == 0 || step >= last - 1 + kEpisodeClearSteps) {
        logged = false;
        felt = 0;
    }
    last = step + 1;
    const bool record = !logged && impactMs > 0.5;
    logged = logged || record;
    const bool feel = felt == 0 || step >= felt - 1 + kContactFeelSteps;
    if (feel)
        felt = step + 1;
    return {record, feel};
}

CarSlot* World::slotAt(std::size_t idx) {
    for (CarSlot& s : slots_)
        if (s.carIndex == idx)
            return &s;
    return nullptr;
}

void World::registerCarJson(std::uint32_t vehicleCode, const std::string& json) {
    nlohmann::json j;
    try {
        j = nlohmann::json::parse(json);
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("car config: ") + e.what());
    }
    RegisteredCar car = readRegisteredCar(j);
    FuelFlow fuel;
    if (j.is_object() && j.contains("config") && j["config"].is_object() && j.contains("fuel") &&
        !j["fuel"].is_null())
        fuel = FuelFlow::fromJson(j["fuel"]);
    for (Registered& r : registered_) {
        if (r.code == vehicleCode) {
            r.car = std::move(car);
            r.fuel = std::move(fuel);
            return;
        }
    }
    registered_.push_back({vehicleCode, std::move(car), std::move(fuel)});
}

void World::loadSetup(std::size_t carIdx, std::span<const std::uint8_t> bytes) {
    const std::size_t idx = gridPlace(carIdx);
    const std::optional<ChassisSetup> setup = decodeChassisSetupWire(bytes);
    if (!setup)
        throw std::runtime_error("setup: not an LCS4 setup");
    setups_[idx] = *setup;
    if (CarSlot* s = slotAt(idx)) {
        if (!s->garage)
            s->garage = SlotGarage{SetupBase::of(s->vehicle.config), std::nullopt, ChassisSetup{}, false};
        applyChassisSetup(s->vehicle, *s->garage, *setup);
    }
}

void World::spawnCar(std::size_t carIdx, std::uint32_t vehicleCode, double x, double y, double z,
                     double yawRad, double speedMs) {
    const std::size_t idx = gridPlace(carIdx);
    for (const double v : {x, y, z, yawRad, speedMs})
        if (!std::isfinite(v))
            throw std::runtime_error("spawn: a place, heading or speed that is not finite");
    const Registered* reg = nullptr;
    for (const Registered& r : registered_)
        if (r.code == vehicleCode)
            reg = &r;
    if (reg == nullptr)
        throw std::runtime_error("spawn: no car " + std::to_string(vehicleCode) + " registered");
    SpawnInputs in;
    in.x = x;
    in.z = z;
    in.yawRad = yawRad;
    in.speedMs = speedMs;
    in.airDensity = airDensity_;
    in.weather = weather_[idx];
    in.tyres = tyres_[idx];
    in.waterMm = waterMm_;
    in.windXz = windXz_;
    in.overtaking = overtaking_[idx];
    in.packageDeg = aero_[idx].packageDeg;
    in.realism = realism_;
    in.setup = setups_[idx].value_or(ChassisSetup{});
    in.car = reg->car;
    in.circuit = circuit_;
    in.inRace = race_[idx].inRace;
    in.timeTrial = race_[idx].timeTrial;
    in.engineWear = engineWear_[idx];
    SpawnedCar car = settleCar(in, *ground_, walls_.get());
    VehiclePhysics& v = car.vehicle;
    spawnOnto(in, v);
    live_[idx].applyTo(v, car.garage.tables && car.garage.tables->cockpitDiff);
    EnergyRules energy = EnergyRules::atSpawn(overtaking_[idx], raceControl_[idx], v, speedMs);
    CarSlot slot(std::move(v), carCodeOf(idx), idx != 0, damageLevels_[idx]);
    slot.carIndex = static_cast<std::uint8_t>(idx);
    slot.vehicleCode = vehicleCode;
    slot.garage = std::move(car.garage);
    // V4's own flow for a measured car, else the registration's
    const std::optional<FuelFlow> own = reg->car.carId ? v4FuelFlow(*reg->car.carId) : std::nullopt;
    slot.fuelFlow = own ? *own : reg->fuel;
    slot.burnsFuel = fuelUse_[idx];
    slot.energy = energy;
    // The place's driver layer, from rest
    if (driverAids_[idx])
        slot.aids.emplace(*driverAids_[idx], slot.vehicle);
    // The wake trails go by slot: a new car starts with none, and one put in between moves the later ones
    // along
    const auto at = std::lower_bound(slots_.begin(), slots_.end(), slot.carIndex,
                                     [](const CarSlot& s, std::uint8_t i) { return s.carIndex < i; });
    const auto k = static_cast<std::size_t>(at - slots_.begin());
    if (at != slots_.end() && at->carIndex == slot.carIndex) {
        *at = std::move(slot);
        wakeTrails_[k] = LagrangianWakeTrail{};
    } else {
        const std::size_t n = slots_.size();
        slots_.insert(at, std::move(slot));
        std::rotate(wakeTrails_.begin() + static_cast<std::ptrdiff_t>(k),
                    wakeTrails_.begin() + static_cast<std::ptrdiff_t>(n),
                    wakeTrails_.begin() + static_cast<std::ptrdiff_t>(n + 1));
        wakeTrails_[k] = LagrangianWakeTrail{};
    }
}

std::vector<ContactIncident> World::incidents() const {
    const std::uint64_t n = std::min<std::uint64_t>(incidentCount_, kIncidentRing);
    std::vector<ContactIncident> out;
    for (std::uint64_t i = incidentCount_ - n; i < incidentCount_; i++)
        out.push_back(incidents_[i % kIncidentRing]);
    return out;
}

void World::startRace(std::uint32_t fieldSeed, std::uint32_t raceCount) {
    for (CarSlot& s : slots_) {
        s.damage.rng = Mulberry32(raceDamageSeed(fieldSeed, raceCount, s.code()));
        s.damage.reset();
        s.vehicle.damageGrip = {1.0, 1.0, 1.0, 1.0};
        s.vehicle.damageToeRad = {};
        s.vehicle.damagePowerMult = 1.0;
        s.vehicle.radiatorBlock = 0.0;
        // A new race, a sound engine
        s.vehicle.engineHealth = EngineHealth{};
        s.setWake(s.wake);
        s.retired = false;
        s.contact = false;
        s.contactSteps = 0;
        s.trackLimits = TrackLimitLatch{};
        if (s.control)
            s.control->reset();
        if (s.aids)
            s.aids->reset(s.vehicle);
        s.energy.raceStarted(s.vehicle);
    }
    incidentCount_ = 0;
    std::fill(pairTouch_.begin(), pairTouch_.end(), PairTouch{});
}

void World::step(std::span<const VehicleInputs> inputs) {
    if (road_)
        placeCarsByOdometer();
    stepWakes();
    stepCars(inputs);
    resolveContacts();
    observeDamage();
    evolveTrack();
    steps_++;
}

bool World::roadIsEven() const {
    return fullGripHeld_ || (trackSurface_ && trackSurface_->even);
}

void World::placeCarsByOdometer() {
    for (CarSlot& s : slots_) {
        s.road = RoadFrame{};
        s.road.sM = s.odometerM;
    }
}

void World::stepWakes() {
    // Each car's trail takes the car's pose and sheds its parcels
    for (std::size_t i = 0; i < slots_.size(); i++) {
        const VehiclePhysics& v = slots_[i].vehicle;
        const double speed = v.speedMs();
        const double fx = v.ez.x;
        const double fz = v.ez.z;
        const double len = js::max(1e-9, std::sqrt(fx * fx + fz * fz));
        const double q = 0.5 * v.airDensity * js::max(1.0, speed * speed);
        WakeEmitterV4 e;
        e.x = v.position.x;
        e.z = v.position.z;
        e.fwdX = fx / len;
        e.fwdZ = fz / len;
        e.speedMs = speed;
        e.cdA = v.aeroDragN / q;
        e.clA = v.aeroDownN / q;
        e.dirtyAir = v.v4DirtyAir;
        wakeTrails_[i].step(e, windXz_, kFixedDt);
    }
}

void World::stepCars(std::span<const VehicleInputs> inputs) {
    const std::size_t n = slots_.size();
    const double pitLimitMs = (circuit_ ? circuit_->pitLimitKmh : kDefaultPitLimitKmh) / 3.6;
    for (std::size_t i = 0; i < n; i++) {
        CarSlot& slot = slots_[i];
        // Each car reads the others' trails for its tow, dirty air and cooling, then steps
        const VehiclePhysics& v = slot.vehicle;
        const WakeSampleV4 w = sampleWakeField(i, {v.position.x, v.position.z}, {v.ez.x, v.ez.z}, v.speedMs(),
                                               wakeTrails_, n, wetness);
        slot.vehicle.setV4Wake(w);
        slot.setWake(v4AeroWake(w));
        VehicleEnv env = VehicleEnv::onGround(*ground_);
        env.walls = walls_.get();
        // Where the car is on the lap: not known without an AI track, so no zone and no lap
        const double progress = std::numeric_limits<double>::quiet_NaN();
        const CircuitRules* circuit = circuit_.get();
        if (circuit != nullptr) {
            env.locateProgress = [progress](double, double) { return progress; };
            env.ersBrakeAheadAt = [circuit](double s) { return circuit->brakeAheadAt(s); };
        }
        // The flaps under race control, in a race: shut while the aids are closed, and a DRS zone armed only
        // on the page's verdict at its detection point
        const RaceControl control = slot.energy.control;
        if (slot.vehicle.inRace) {
            env.flapsBarred = [control] { return control.aidsLocked; };
            env.drsEligibleAtDetection = [control](std::size_t) {
                return control.detectionOk.value_or(true);
            };
        }
        const VehicleInputs none;
        stepAlone(slot, i < inputs.size() ? inputs[i] : none, env, pitLimitMs);
    }
}

void World::stepAlone(CarSlot& slot, const VehicleInputs& input, const VehicleEnv& env, double pitLimitMs) {
    slot.contact = false;
    VehiclePhysics& vehicle = slot.vehicle;
    vehicle.aiLitePhysics = slot.aiLite && !allFull2kHz;
    if (road_) {
        const Road& e = *road_;
        const bool even = roadIsEven();
        const RoadFrame r = slot.road;
        RoadSample sample;
        e.sampleInto(even ? slot.odometerM : r.sM, r.lateralM, r.racingLineLatM, wetness, wetSeverity,
                     sample);
        intoEvolution(sample, slot.evolution);
        if (even) {
            // All of its tyres' grip everywhere on it, and no marbles
            slot.evolution.wheelGripMultiplier = {1.0, 1.0, 1.0, 1.0};
            slot.evolution.wheelMarbleLevel = {};
        } else {
            // Each wheel on the rubber, the marbles and the water under it
            WheelsOnRoad on;
            const auto [tx, tz] = r.tangent;
            const bool known = tx != 0.0 || tz != 0.0;
            std::array<std::optional<std::array<double, 2>>, 4> wheels;
            for (std::size_t k = 0; k < 4; k++)
                if (known)
                    wheels[k] = std::array<double, 2>{vehicle.wheels[kEvolutionWheels[k]].hardpointWorld.x,
                                                      vehicle.wheels[kEvolutionWheels[k]].hardpointWorld.z};
            const auto& ch = vehicle.config.chassis;
            const double halfTrack = 0.25 * (ch.trackWidthFront + ch.trackWidthRear);
            projectWheelsToTrackSLat(r.sM, r.lateralM, e.length(), {vehicle.position.x, vehicle.position.z},
                                     {tx, tz}, {-tz, tx}, wheels, vehicle.wheelbaseM, halfTrack, on.s,
                                     on.lat);
            std::array<double, 4> water{};
            bool anyWater = false;
            for (std::size_t k = 0; k < 4; k++) {
                water[k] = vehicle.wheelWaterDepthMm(kEvolutionWheels[k]);
                anyWater = anyWater || water[k] > 0.0;
            }
            // (a dry wheel beside a wet one is dry, as the tyre has it)
            const double noFilm = anyWater ? 0.0 : vehicle.wetness;
            e.sampleWheels(on.s, on.lat, r.racingLineLatM, water, noFilm, wetSeverity, sample);
            for (std::size_t k = 0; k < 4; k++) {
                slot.evolution.wheelGripMultiplier[k] =
                    shareOfBest(sample.wheelGrip[k], vehicle.wheelWetness(kEvolutionWheels[k]));
                slot.evolution.wheelMarbleLevel[k] = sample.wheelMarbles[k];
            }
            slot.wheelsAt = on;
        }
        vehicle.setTrackEvolutionSample(&slot.evolution);
    }
    VehicleInputs vin = input;
    // A controlled car's energy is the computer's (at the default driver's skill until drivers come)
    std::optional<AiEnergyDriver> aiEnergy;
    if (slot.control) {
        aiEnergy = AiEnergyDriver{std::numeric_limits<double>::infinity(), kDefaultAiSkill, std::nullopt};
        const AiControlOutput out = slot.control->update(kFixedDt, slot.controlState(), slot.clearBehind);
        aiEnergy->capMs = out.speedCapMs;
        // Startled, spinning or stopped, the hands are the control's (the autopilot's wait for drivers)
        if (!out.autopilot) {
            vin = VehicleInputs{};
            vin.throttle = out.inputs.throttle;
            vin.brake = out.inputs.brake;
            vin.steer = out.inputs.analogSteer;
        }
    } else if (slot.aids) {
        // The player's own hands: through the driver layer
        DriverDevices devices;
        if (slot.devices)
            devices = *slot.devices;
        else
            devices.steer = vin.steer;
        vin = slot.aids->command(vehicle, vin, devices, slot.lastSteer, kFixedDt);
        slot.aids->driveDownshift(vehicle, vin, kFixedDt);
        slot.aids->beforeStep(vehicle);
    }
    slot.lastSteer = std::isfinite(vin.steer) ? vin.steer : 0.0;
    // The pit limiter has the last word on the pedals
    if (slot.pitLimiter)
        vin = speedLimited(vin, vehicle.speedMs(), pitLimitMs);
    // A dry tank: no power
    if (slot.dry())
        vin.ignitionCut = 0.0;
    slot.energy.apply(vehicle, vin, aiEnergy);
    vehicle.step(kFixedDt, vin, env);
    if (slot.recoverIfLost(env))
        return;
    slot.observeTrackLimits(*env.ground);
    // Fuel burnt this step: the car gets lighter step by step
    const double fuel = vehicle.fuelMassKg();
    if (slot.burnsFuel && fuel > 0.0) {
        const double burnt = slot.fuelFlow.burnKg(vehicle, kFixedDt);
        if (burnt > 0.0)
            vehicle.setFuelMass(js::max(0.0, fuel - burnt));
    }
    if (!slot.control && slot.aids)
        slot.aids->afterStep(vehicle, kFixedDt);
    std::optional<CarSlot::WallHit> hit;
    vehicle.drainEvents([&](const VehicleEvent& ev) {
        if (ev.kind == VehicleEvent::Kind::WallImpact)
            hit = CarSlot::WallHit{ev.speedMs, ev.localX, ev.localZ};
    });
    slot.wallHit = hit;
}

void World::resolveContacts() {
    const std::size_t n = slots_.size();
    RigidBodyCollisionCar boxA;
    RigidBodyCollisionCar boxB;
    for (std::size_t a = 0; a < n; a++) {
        for (std::size_t b = a + 1; b < n; b++) {
            CarSlot& sa = slots_[a];
            CarSlot& sb = slots_[b];
            const ObbCarState oa = ObbCarState::of(sa.vehicle);
            const ObbCarState ob = ObbCarState::of(sb.vehicle);
            // The boxes' reaches, and a car above or below is no contact
            const double dx = ob.worldX - oa.worldX;
            const double dz = ob.worldZ - oa.worldZ;
            const double reach = sa.contactBox.reachM + sb.contactBox.reachM;
            if (dx * dx + dz * dz > reach * reach || std::abs(ob.worldY - oa.worldY) > 2.0)
                continue;
            fillObb(oa, sa.contactBox, boxA);
            fillObb(ob, sb.contactBox, boxB);
            const ObbCollisionResolution hit =
                resolveCarToCarObbCollision(boxA, boxB, kObbRestitution, kObbFriction);
            if (!hit.collided)
                continue;
            sa.contact = true;
            sb.contact = true;
            sa.contactSteps++;
            sb.contactSteps++;
            // The pair's episode: a new one after they have been apart for a second
            const std::size_t pa = sa.carIndex;
            const std::size_t pb = sb.carIndex;
            const auto [record, feel] = pairTouch_[std::min(pa, pb) * kMaxGridCars + std::max(pa, pb)].touch(
                steps_, hit.impactSpeedMs);
            const double yawCap = kV4ContactMaxDyawRads;
            const double dvCap = fieldContactDvCap(hit.impactSpeedMs);
            // `afterContact` of each: an impact over 1 m/s damages it where it landed (the knock to a
            // computer driver's hands waits for them)
            const std::optional<AiControlCarState> stateA =
                sa.control ? std::optional(sa.controlState()) : std::nullopt;
            const std::optional<AiControlCarState> stateB =
                sb.control ? std::optional(sb.controlState()) : std::nullopt;
            const auto after = [&](CarSlot& s, const RigidBodyCollisionCar& box,
                                   const std::optional<AiControlCarState>& before, const ObbDeltas& d) {
                if (s.control && before) {
                    // The lateral part of the speed change, in the car's own frame (left = (fwdZ, -fwdX))
                    const double dvLat = std::abs(d.dvx * box.fwdZ - d.dvz * box.fwdX);
                    if (std::abs(d.dyaw) > kKnockYawRads || dvLat > kKnockLateralMs ||
                        hit.impactSpeedMs > 3.0)
                        s.control->knock(*before, std::abs(d.dyaw) > 2.0 * kKnockYawRads ||
                                                      dvLat > 2.0 * kKnockLateralMs ||
                                                      hit.impactSpeedMs > 4.0);
                }
                if (hit.impactSpeedMs > 1.0) {
                    const auto [lx, lz] =
                        worldToCarLocal(hit.contactX, hit.contactZ, box.x, box.z, box.fwdX, box.fwdZ);
                    s.damage.registerImpact({lx, lz, hit.impactSpeedMs, ImpactSource::Car});
                }
            };
            const ObbDeltas da =
                applyObbDeltas(sa.vehicle, hit.posDeltaA, hit.velDeltaA, hit.yawDeltaA, dvCap, yawCap);
            if (feel)
                after(sa, boxA, stateA, da);
            const ObbDeltas db =
                applyObbDeltas(sb.vehicle, hit.posDeltaB, hit.velDeltaB, hit.yawDeltaB, dvCap, yawCap);
            if (feel)
                after(sb, boxB, stateB, db);
            if (record) {
                incidents_[incidentCount_ % kIncidentRing] =
                    ContactIncident{steps_, static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(b),
                                    hit.impactSpeedMs, sa.road.sM};
                incidentCount_++;
            }
        }
    }
}

void World::observeDamage() {
    for (CarSlot& slot : slots_) {
        if (slot.wallHit) {
            const CarSlot::WallHit h = *slot.wallHit;
            slot.wallHit.reset();
            if (h.speedMs >= kKnockWallMs && slot.control)
                slot.control->knock(slot.controlState(), false);
            slot.damage.registerImpact({h.localX, h.localZ, h.speedMs, ImpactSource::Wall});
        }
        // A failed engine puts the car out
        if (slot.vehicle.engineHealth.failed && !slot.retired) {
            slot.retired = true;
            if (slot.control)
                slot.control->retire();
        }
        if (slot.damage.pristine())
            continue;
        const CarDamageEffects e = slot.damage.effects();
        slot.applyDamageEffects(e);
        // A computer's car is out once wrecked
        const bool wrecked = slot.control && slot.damage.overall() >= kWreckedOverall;
        if ((slot.damage.terminal || wrecked) && !slot.retired) {
            slot.retired = true;
            if (slot.control)
                slot.control->retire();
        }
    }
}

void World::evolveTrack() {
    const bool even = roadIsEven();
    if (road_) {
        Road& e = *road_;
        for (const CarSlot& slot : slots_) {
            const RoadFrame r = slot.road;
            const VehiclePhysics& v = slot.vehicle;
            if (even) {
                e.carPass(slot.odometerM, r.lateralM, r.racingLineLatM, slidingPowerW(v), kFixedDt);
                continue;
            }
            const double speed = v.speedMs();
            if (speed > kRollingMs) {
                for (std::size_t k = 0; k < 4; k++) {
                    const std::size_t i = kEvolutionWheels[k];
                    const double dry = 1.0 - v.wheelWetness(i);
                    e.wheelPass(slot.wheelsAt.s[k], slot.wheelsAt.lat[k], r.racingLineLatM,
                                wheelSlidingPowerW(v.wheels[i], speed), kFixedDt * dry);
                }
            }
        }
        if (trackSurface_ && !even && trackSurface_->rain > 0.0)
            e.rainOn(trackSurface_->rain, kFixedDt);
        const double base = e.baseTemperature;
        const double wind = std::sqrt(windXz_[0] * windXz_[0] + windXz_[1] * windXz_[1]);
        AsphaltWeather env = AsphaltWeather::neutral(base);
        if (sky_) {
            env = AsphaltWeather{.air = sky_->airC,
                                 .sun = sky_->solarWm2,
                                 .cloud = sky_->cloud,
                                 .wind = wind,
                                 .humidity = sky_->humidity,
                                 .water = waterMm_,
                                 .deep = base};
        } else {
            env.water = waterMm_;
            env.wind = wind;
        }
        e.stepAsphalt(kFixedDt, env);
    }
    for (CarSlot& slot : slots_) {
        const double d = slot.vehicle.speedMs() * kFixedDt;
        if (std::isfinite(d))
            slot.odometerM += d;
        if (!slot.retired && slot.vehicle.wallContactStep && slot.vehicle.speedMs() > kWallContactMinSpeedMs)
            slot.wallContactS += kFixedDt;
    }
}

// ---- the road

void World::initTrackEvolution(double trackLengthM, double baseTrackTempC) {
    const double len = std::isfinite(trackLengthM) ? trackLengthM : 0.0;
    const double base = std::isfinite(baseTrackTempC) ? baseTrackTempC : kDefaultTrackTempC;
    Road e(len, base);
    e.enableAsphalt(AsphaltMaterial{});
    // The session's road: its rate and its preset's rubber, or held at full grip
    if (trackSurface_) {
        e.pace = trackSurface_->timeScale;
        e.reset(trackSurface_->preset);
    }
    if (fullGripHeld_)
        e.holdFullGrip(true);
    road_ = std::move(e);
}

void World::setTrackSurfaceJson(const std::string& json) {
    const TrackSurface t = TrackSurface::fromJson(json);
    trackSurface_ = t;
    if (road_)
        road_->pace = t.timeScale;
}

void World::holdFullGrip(bool on) {
    fullGripHeld_ = on;
    if (road_)
        road_->holdFullGrip(on);
}

void World::resetTrackEvolution() {
    if (!road_)
        throw std::runtime_error("track evolution: none running");
    road_->reset(trackSurface_ ? rubberOf(trackSurface_->preset) : kBaselineRubber);
    const double base = road_->baseTemperature;
    if (auto& a = road_->asphalt())
        *a = AsphaltGrid<kRoadStretches>(a->material, base);
}

// ---- the setters

void World::setWind(double windXMs, double windZMs) {
    const auto f = [](double x) { return std::isfinite(x) ? x : 0.0; };
    windXz_ = {f(windXMs), f(windZMs)};
    for (CarSlot& s : slots_)
        if (!weather_[s.carIndex])
            s.vehicle.windWorld = Vec3{windXz_[0], 0.0, windXz_[1]};
}

void World::setSky(double solarWm2, double cloud, double humidity, double airC) {
    const auto check = [](double x, double lo, double hi, const char* what) {
        if (!(std::isfinite(x) && x >= lo && x <= hi))
            throw std::runtime_error(std::string("sky: ") + what + " is out of its range");
        return x;
    };
    sky_ = Sky{check(solarWm2, 0.0, 1500.0, "solarWm2"), check(cloud, 0.0, 1.0, "cloud"),
               check(humidity, 0.0, 1.0, "humidity"), check(airC, -60.0, 70.0, "airC")};
}

void World::setAirDensity(double rho) {
    if (!(std::isfinite(rho) && rho > 0.0))
        return;
    airDensity_ = rho;
    for (CarSlot& s : slots_)
        s.vehicle.airDensity = weather_[s.carIndex] ? weather_[s.carIndex]->airDensity(rho) : rho;
}

void World::setWaterMm(double mm) {
    const double w = std::isfinite(mm) ? js::max(0.0, mm) : 0.0;
    waterMm_ = w;
    wetness = wetnessOfWater(w);
    for (CarSlot& s : slots_)
        if (!weather_[s.carIndex])
            s.vehicle.waterMm = w;
}

void World::loadCircuitJson(const std::string& json) {
    auto c = std::make_shared<const CircuitRules>(CircuitRules::fromJson(json));
    for (CarSlot& s : slots_)
        CircuitRules::applyTo(c.get(), overtaking_[s.carIndex], s.vehicle);
    circuit_ = std::move(c);
}

void World::setFuelUse(std::size_t carIdx, bool on) {
    const std::size_t idx = gridPlace(carIdx);
    fuelUse_[idx] = on;
    if (CarSlot* s = slotAt(idx))
        s->burnsFuel = on;
}

void World::setRaceFuel(std::size_t carIdx, std::optional<std::pair<double, bool>> load) {
    const std::size_t idx = gridPlace(carIdx);
    if (load && !std::isfinite(load->first))
        throw std::runtime_error("race fuel: needKg is not a number");
    CarSlot* s = slotAt(idx);
    if (s == nullptr)
        throw std::runtime_error("race fuel: no car at grid place " + std::to_string(idx));
    if (!s->garage)
        s->garage = SlotGarage{SetupBase::of(s->vehicle.config), std::nullopt, ChassisSetup{}, false};
    SlotGarage& g = *s->garage;
    const GarageTables t = g.tables.value_or(GarageTables{});
    double kg = 0.0;
    if (load) {
        const double offset = load->second ? g.chassis.fuelDeltaKg : 0.0;
        kg = js::max(t.fuelMinKg, js::min(t.fuelMaxKg, load->first + offset));
    } else {
        kg = t.startingFuelKg(g.chassis.fuelDeltaKg);
    }
    g.raceFuel = load.has_value();
    s->vehicle.setFuelMass(kg);
    s->vehicle.refreshStaticGeometry();
}

void World::setCarFuel(std::size_t carIdx, double kg, bool burns) {
    const std::size_t idx = gridPlace(carIdx);
    if (idx == 0 || !std::isfinite(kg) || kg < 0.0)
        throw std::runtime_error("field fuel requires a field slot and a finite nonnegative load");
    CarSlot* s = slotAt(idx);
    if (s == nullptr)
        throw std::runtime_error("field fuel: no car at grid place " + std::to_string(idx));
    if (!s->garage)
        s->garage = SlotGarage{SetupBase::of(s->vehicle.config), std::nullopt, ChassisSetup{}, false};
    const double tank = s->garage->tables.value_or(GarageTables{}).fuelMaxKg;
    s->garage->raceFuel = true;
    s->vehicle.setFuelMass(std::min(kg, tank));
    s->vehicle.refreshStaticGeometry();
    s->burnsFuel = burns;
    fuelUse_[idx] = burns;
}

void World::setSimRealismJson(const std::string& json) {
    const SimRealismFlags flags = simRealismFromJson(json);
    realism_ = flags;
    for (CarSlot& s : slots_)
        s.vehicle.realism = flags;
}

void World::setOvertakingRules(std::size_t carIdx, const std::string& name) {
    const std::size_t idx = gridPlace(carIdx);
    const OvertakingRules rules = overtakingRulesNamed(name);
    overtaking_[idx] = rules;
    const bool lowGrip = weather_[idx] && weather_[idx]->lowGrip;
    if (CarSlot* s = slotAt(idx)) {
        CircuitRules::applyTo(circuit_.get(), rules, s->vehicle);
        applyLowGrip(s->vehicle, lowGrip, rules);
        s->energy.rules = rules;
    }
}

void World::setWeatherJson(std::size_t carIdx, const std::string& json) {
    const std::size_t idx = gridPlace(carIdx);
    const WeatherSample w = WeatherSample::fromJson(json);
    weather_[idx] = w;
    if (CarSlot* s = slotAt(idx))
        w.applyTo(s->vehicle, airDensity_.value_or(s->vehicle.config.aero.airDensity), overtaking_[idx]);
}

void World::setTyresJson(std::size_t carIdx, const std::string& json) {
    const std::size_t idx = gridPlace(carIdx);
    nlohmann::json j;
    try {
        j = nlohmann::json::parse(json);
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("tyres: ") + e.what());
    }
    const TyreChoice t = TyreChoice::fromJson(j);
    tyres_[idx] = t;
    if (CarSlot* s = slotAt(idx)) {
        VehiclePhysics& v = s->vehicle;
        if (t.compound)
            v.setCompound(compoundForSlot(v.config, *t.compound));
        t.applyCamber(v);
        t.applyColdPressures(v);
    }
}

void World::setAeroJson(std::size_t carIdx, const std::string& json) {
    const std::size_t idx = gridPlace(carIdx);
    const AeroChoice a = AeroChoice::fromJson(json);
    aero_[idx] = a;
    if (CarSlot* s = slotAt(idx))
        s->vehicle.setV4AeroPackageDeg(a.packageDeg);
}

void World::setRaceSessionJson(std::size_t carIdx, const std::string& json) {
    const std::size_t idx = gridPlace(carIdx);
    const RaceSession r = RaceSession::fromJson(json);
    race_[idx] = r;
    if (CarSlot* s = slotAt(idx)) {
        const bool wasRacing = s->vehicle.inRace;
        r.applyTo(s->vehicle);
        s->energy.sessionChanged(s->vehicle, wasRacing);
    }
}

void World::setRaceControlJson(std::size_t carIdx, const std::string& json) {
    const std::size_t idx = gridPlace(carIdx);
    const RaceControl rc = raceControl_[idx].patched(json);
    raceControl_[idx] = rc;
    if (CarSlot* s = slotAt(idx))
        s->energy.setControl(rc, s->vehicle);
}

void World::setEnergyButtons(std::size_t carIdx, EnergyButtons buttons) {
    CarSlot* s = slotAt(gridPlace(carIdx));
    if (s == nullptr)
        throw std::runtime_error("energy buttons: no car at grid place " + std::to_string(carIdx));
    s->energy.buttons = buttons;
}

void World::setLiveControlsJson(std::size_t carIdx, const std::string& json) {
    const std::size_t idx = gridPlace(carIdx);
    const LiveControls::Read read = LiveControls::fromJson(json, live_[idx]);
    live_[idx] = read.after;
    if (driverAids_[idx])
        read.now.applyToAids(*driverAids_[idx]);
    if (CarSlot* s = slotAt(idx)) {
        const bool cockpitDiff = s->garage && s->garage->tables && s->garage->tables->cockpitDiff;
        read.now.applyTo(s->vehicle, cockpitDiff);
        if (s->aids)
            read.now.applyToAids(s->aids->config);
    }
}

void World::setDriverAidsJson(std::size_t carIdx, const std::string& json) {
    const std::size_t idx = gridPlace(carIdx);
    std::optional<DriverAidsConfig> config = DriverAidsConfig::fromJson(json);
    if (!config->enabled)
        config.reset();
    if (CarSlot* s = slotAt(idx)) {
        s->aids.reset();
        if (config)
            s->aids.emplace(*config, s->vehicle);
    }
    driverAids_[idx] = config;
}

void World::setDriverDevices(std::size_t carIdx, const DriverDevices& devices) {
    const std::size_t idx = gridPlace(carIdx);
    if (CarSlot* s = slotAt(idx))
        s->devices = devices;
}

void World::setDamageLevel(std::size_t carIdx, const std::string& name) {
    const std::size_t idx = gridPlace(carIdx);
    const std::optional<DamageLevel> level = damageLevelNamed(name);
    if (!level)
        throw std::runtime_error("damage: \"" + name + "\" is not off, reduced or full");
    damageLevels_[idx] = *level;
    if (CarSlot* s = slotAt(idx))
        s->damage.level = *level;
}

void World::setEngineWear(std::size_t carIdx, bool on) {
    const std::size_t idx = gridPlace(carIdx);
    engineWear_[idx] = on;
    if (CarSlot* s = slotAt(idx))
        s->vehicle.engineWear = on;
}

const LagrangianWakeTrail* World::wakeTrail(std::size_t i) const {
    return i < slots_.size() ? &wakeTrails_[i] : nullptr;
}

} // namespace lcd::v4
