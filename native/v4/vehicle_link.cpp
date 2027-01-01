#include "v4/vehicle_link.hpp"

#include "sim/car_data.hpp"
#include "sim/vehicle.hpp"
#include "sim/walls.hpp"
#include "v4/own_controls.hpp"
#include "v4/road.hpp"
#include "v4/rust.hpp"
#include "v4/spawn.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <optional>
#include <span>

namespace lcd::v4 {

namespace {

Vector3 ours(const Vec3& v) {
    return {v.x, v.y, v.z};
}

/// The program's walls as V4 asks for them
class WallsLink final : public WallQuery {
public:
    explicit WallsLink(const Walls& walls) : walls_(walls) {}
    std::span<const float> segments() const override {
        const auto& faces = walls_.faces();
        return faces.empty() ? std::span<const float>()
                             : std::span<const float>(&faces.front().ax, faces.size() * 6);
    }
    std::size_t near(double x, double z, double radius, std::span<int> out) const override {
        constexpr std::size_t kMost = 256;
        std::array<const WallFace*, kMost> found{};
        const std::size_t count =
            walls_.near({x, z}, radius, std::span(found).first(std::min(out.size(), kMost)));
        for (std::size_t i = 0; i < count; i++)
            out[i] = static_cast<int>(found[i] - walls_.faces().data());
        return count;
    }

private:
    const Walls& walls_;
};
static_assert(sizeof(WallFace) == 6 * sizeof(float));

/// V4's state into the program's, as the trial's bridge wrote it and its reader read it (the rows of
/// `tests/v4_drive_test.cpp`'s `rowOf`, which are the Rust's). Returns the hardest hit on a barrier in this
/// step
WallImpact putState(VehiclePhysics& v, double pullMean, VehicleState& s) {
    WallImpact hit;
    v.drainEvents([&](const VehicleEvent& e) {
        if (e.kind == VehicleEvent::Kind::WallImpact && e.speedMs > hit.speed)
            hit = {e.speedMs, {e.localX, e.localZ}};
    });
    s.position = ours(v.position);
    s.orientation.x = v.quaternion.x;
    s.orientation.y = v.quaternion.y;
    s.orientation.z = v.quaternion.z;
    s.orientation.w = v.quaternion.w;
    s.velocity = ours(v.velocity);
    s.turning = ours(v.angularVelocity);
    s.bodyTwist = v.chassisTwistRad;
    s.bodyTwistSpeed = v.chassisTwistVelRadS;
    Drivetrain& d = s.drive;
    d.gear = v.gear;
    d.engineSpeed = v.engineOmega;
    d.plate = v.icePlate;
    d.boost = v.turboBoost;
    for (std::size_t i = 0; i < 4 && i < d.moreBoosts.size(); i++)
        d.moreBoosts[i] = i < v.extraTurboBoosts.size() ? v.extraTurboBoosts[i] : 0.0;
    d.clutch = v.clutchEngagement;
    d.clutchSlip = v.clutchSlipNorm;
    d.locking = v.lsdLockTorque;
    d.shaftTwist = v.shaftTwistMeanRad;
    d.shaftTwistDifference = v.shaftTwistHalfDiffRad;
    d.brakeShare = v.dynamicBrakeBias;
    d.enginePower = v.iceMechanicalPowerW;
    d.shaftPower = v.driveshaftPowerW;
    d.shifting = v.shiftTimer;
    d.limiting = v.limiterTimer;
    d.sinceUp = v.sinceUpshiftS;
    d.sinceDown = v.sinceDownshiftS;
    d.waiting = static_cast<int>(v.pendingShift);
    d.stall.stalled = v.stall.stalled();
    AirForces& a = s.air;
    a.frontHeight = v.rideFront;
    a.rearHeight = v.rideRear;
    a.downforce = v.aeroDownN;
    a.frontDownforce = v.aeroFrontN;
    a.rearDownforce = a.downforce - a.frontDownforce;
    a.drag = v.aeroDragN;
    a.yaw = v.aeroYawDeg;
    s.steering.now = v.telemetry.ffbTorqueNorm;
    s.steering.mean = pullMean;
    s.walls.now = v.wallContactNow;
    s.walls.hardest = v.wallContactPeakMs;
    s.walls.inStep = v.wallContactStep;
    s.walls.hardestInStep = v.wallImpactStep;
    s.longitudinalG = v.telemetry.lonG;
    s.lateralG = v.telemetry.latG;
    s.force = ours(v.force);
    s.torque = ours(v.torque);
    s.push = ours(v.bodySpecificForce);
    for (std::size_t i = 0; i < 4; i++) {
        const WheelState& w = v.wheels[i];
        VehicleWheel& o = s.wheels[i];
        o.mount = ours(w.hardpoint);
        o.restLength = w.staticHubDist;
        o.preload = w.springPreload;
        o.mountPlace = ours(w.hardpointWorld);
        o.mountSpeed = ours(w.hardpointVel);
        o.ground = w.ground;
        o.grounded = w.grounded;
        o.contactHeight = w.contactY;
        o.hubHeight = w.hubY;
        o.hubSpeed = w.hubVy;
        o.travel = w.compression;
        o.travelSpeed = w.compressionVel;
        o.springForce = w.suspensionForce;
        o.stopGap = w.bumpStopTravel;
        o.deflection = w.deflection;
        o.loadedRadius = w.loadedRadius;
        o.rollingRadius = w.rollingRadius;
        o.patchHalfLength = w.patchHalfLengthM;
        o.tyreRate = w.verticalRate;
        o.load = w.fz;
        const KerbHitState& k = w.kerbHit;
        KerbHits& ok = o.kerb;
        ok.load = k.loadFastN;
        ok.mean = k.loadMeanN;
        ok.hit = k.hitN;
        ok.power = k.hitPowN2;
        ok.rate = k.hitRateHz;
        ok.sinceHit = k.sinceHitS;
        ok.armed = k.armed;
        ok.sinceFelt = k.sinceFeltS;
        ok.feltInRow = k.feltRun;
        ok.feltArmed = k.feltArmed;
        o.forceAlong = w.fx;
        o.forceSideways = w.fy;
        o.aligning = w.mz;
        o.aligningAtRack = w.mzRack;
        o.twisting = w.mzTwist;
        o.twistingAtRack = w.mzTwistRack;
        o.twist = w.twistRad;
        o.ownSteer = w.twistSteerRad;
        o.tipping = w.mx;
        o.gyro = w.gyroSteerNm;
        o.spin = w.omega;
        o.rotation = w.rotationRad;
        o.steer = w.steerRad;
        o.toe = w.toeRad;
        o.steeringFlex = w.complianceRad;
        o.flex.camber = w.camberComplianceRad;
        o.flex.steer = w.rearToeComplianceRad;
        o.trail = w.casterTrailM;
        o.scrub = w.scrubRadiusM;
        o.camber = w.camberLeftRad;
        o.slipRatio = w.slipRatio;
        o.sideSlip = w.tanSlipAngle;
        o.slipAngle = w.slipAngleRad;
        o.slip = w.slipOfPeak;
        o.peakSlipAngle = w.peakSlipAngleRad;
        o.peakBraking = w.peakBrakeSlipRatio;
        o.peakDriving = w.peakDriveSlipRatio;
        o.gripUsed = w.circleFraction;
        o.corneringStiffness = w.corneringStiffness;
        o.frictionY = w.muY;
        o.frictionX = w.muX;
        o.grip = w.gripState;
        o.heatGrip = w.thermalGrip;
        o.conditionGrip = w.conditionGrip;
        o.speedAlong = w.vx;
        o.speedSideways = w.vy;
        o.sliding = w.slipVelX;
        o.stripLoads = w.bandLoadShares;
        o.heat.surface = w.bandTempsC;
        o.heat.flash = w.bandFlashC;
        // As the trial's bridge sent them: what V4 calls the core is our carcass, and its carcass our bulk
        o.heat.carcass = w.bandCoreTempsC;
        o.heat.bulk = w.bandCarcassTempsC;
        o.heat.meanSurface = w.surfaceTempC;
        o.heat.meanFlash = w.flashTempC;
        o.heat.core = w.coreTempC;
        o.heat.rim = w.rimTempC;
        o.heat.gas = w.gasTempC;
        o.wear.strips = w.bandWear;
        o.wear.mean = w.wear;
        o.wear.around = w.circumferentialWear;
        o.wear.flatSpot = w.flatSpotSeverity;
        o.wear.graining = w.grainLevel;
        o.wear.blistering = w.blisterLevel;
        o.wear.dirt = w.dirtyLevel;
        o.wear.overheated = w.bandHeatHistoryKs;
        o.wear.wornGrip = w.bandWearGrip;
        o.wear.overheatedGrip = w.bandHeatGrip;
        o.radiusLoss = w.flatSpotRadiusDropM;
        o.coldPressure = w.coldPressurePsi;
        o.pressure = w.pressurePsi;
        const BrakeDiscState& disc = w.brakeDisc;
        o.disc.surface = disc.surfaceTempC;
        o.disc.core = disc.coreTempC;
        o.disc.glazing = disc.padGlazingFactor;
        o.disc.grip = disc.muFactor;
        o.disc.thickness = disc.discThicknessMm;
        o.disc.newThickness = disc.initialThicknessMm;
        o.brakeLine = w.brakePressure;
        o.discTorque = w.brakeFrictionTorqueNm;
        o.brakeTorque = w.brakeTorqueNm;
        o.driveTorque = w.driveTorqueNm;
    }
    return hit;
}

class V4Car final : public OtherPhysics {
public:
    V4Car(SpawnedCar made, const CarData& data)
        : car_(std::move(made.vehicle)), garage_(std::move(made.garage)), fitted_(data.fitted),
          own_(data.controls, data.chassis.steeringRatio) {}

    void place(Vehicle& car, GroundPoint where, double heading, double speed, bool keepTyres) override {
        take(car, {});
        car_.coldGarageStart = car.setup.coldStart;
        const std::optional<WallsLink> walls = wallsOf(car);
        car_.reset(where.x, where.z, heading, speed, keepTyres, car.ground(), walls ? &*walls : nullptr);
        car_.coldGarageStart = false;
        own_.reset();
        const double pull = car_.takeFfbAverage();
        putState(car_, pull, car.state());
        putEnergy(car);
        car.state().steering.settled = car.state().steering.mean;
    }

    void step(Vehicle& car, const DriverInput& input) override {
        const VehicleInputs hands = take(car, input);
        const std::optional<WallsLink> walls = wallsOf(car);
        VehicleEnv env = VehicleEnv::onGround(car.ground());
        env.walls = walls ? &*walls : nullptr;
        own_.step(car_, hands, kStep);
        own_.applyRearSteer(car_);
        car_.step(kStep, hands, env);
        const double pull = car_.takeFfbAverage();
        car_.ffbSubframeLen = 0;
        const WallImpact hit = putState(car_, pull, car.state());
        putEnergy(car);
        if (hit.speed > 0.0 && car.onWallImpact)
            car.onWallImpact(hit);
    }

    void fitTyres(Vehicle& car, std::size_t compound) override {
        const auto slot = static_cast<std::size_t>(std::ranges::find(fitted_, compound) - fitted_.begin());
        constexpr std::array kSlots{CompoundSlot::Soft, CompoundSlot::Medium, CompoundSlot::Hard,
                                    CompoundSlot::Intermediate, CompoundSlot::Wet};
        car_.fitNewTyreSet(compoundForSlot(car_.config, kSlots[std::min(slot, kSlots.size() - 1)]));
        // Only the tyres' part: V4 may not know yet where the car is
        VehicleState now = car.state();
        putState(car_, car_.telemetry.ffbTorqueNorm, now);
        for (std::size_t i = 0; i < now.wheels.size(); i++) {
            VehicleWheel& wheel = car.state().wheels[i];
            wheel.heat = now.wheels[i].heat;
            wheel.wear = now.wheels[i].wear;
            wheel.radiusLoss = now.wheels[i].radiusLoss;
            wheel.coldPressure = now.wheels[i].coldPressure;
            wheel.pressure = now.wheels[i].pressure;
        }
    }

    void setColdPressure(Vehicle& car, std::size_t wheel, double pressure) override {
        car_.wheels[wheel].coldPressurePsi = pressure;
        car_.refreshTyrePressures();
        VehicleWheel& now = car.state().wheels[wheel];
        now.coldPressure = pressure;
        now.pressure = car_.wheels[wheel].pressurePsi;
    }

    void refit(Vehicle& car) override {
        car_.setFuelMass(car.fuel());
        car_.refreshStaticGeometry();
    }

    void setGarage(Vehicle& car, const lcd::ChassisSetup& setup, AeroPackage package) override {
        // The program's 55 fields are the wire's first; V4's six more stay as they are
        v4::ChassisSetup wire;
        std::array<double, kSetupWireFieldCount> all = wire.toArray();
        for (std::size_t i = 0; i < kChassisFields; i++)
            all[i] = setup[static_cast<ChassisField>(i)];
        wire = v4::ChassisSetup::fromArray(all);
        const double fuel = car_.fuelMassKg();
        applyChassisSetup(car_, garage_, clampChassisSetup(wire));
        car_.setV4AeroPackageDeg(car.car().aeroPackages[static_cast<std::size_t>(package)]);
        car_.config.suspensions.front.staticCamber = car.car().front.camber;
        car_.config.suspensions.rear.staticCamber = car.car().rear.camber;
        car_.axles[0].spec.staticCamber = car.car().front.camber;
        car_.axles[1].spec.staticCamber = car.car().rear.camber;
        car_.tyreBlankets = car.setup.blankets;
        car_.setFuelMass(fuel);
        car_.refreshStaticGeometry();
        refit(car);
    }

private:
    static constexpr double kStep = 0.002;

    /// What the battery holds, as a share, or none for a car V4 gives none
    std::optional<double> charge() const {
        if (car_.config.eAxle && car_.config.eAxle->battery && car_.eAxleBatteryJ > 0.0)
            return car_.eAxleCharge;
        if (car_.config.ers.ersMaxCharge > 0.0)
            return car_.ersEnergyJ / car_.config.ers.ersMaxCharge;
        return std::nullopt;
    }

    void setCharge(double share) {
        share = std::clamp(share, 0.0, 1.0);
        if (car_.config.eAxle && car_.config.eAxle->battery && car_.eAxleBatteryJ > 0.0)
            car_.eAxleCharge = share;
        else if (car_.config.ers.ersMaxCharge > 0.0)
            car_.ersEnergyJ = share * car_.config.ers.ersMaxCharge;
    }

    /// V4's battery, coolant and motor in the program's readings. The battery as a share of the program's
    /// capacity, which the HUD and the car's own energy rules divide by
    void putEnergy(Vehicle& car) {
        Drivetrain& d = car.state().drive;
        if (car.car().hybrid)
            if (const std::optional<double> share = charge())
                d.battery = *share * car.car().hybrid->capacity;
        shownBattery_ = d.battery;
        if (car_.coolantModel)
            d.coolant = car_.coolantTempC;
        d.motorTorque = car_.lastMotorDriveNm;
    }

    static std::optional<WallsLink> wallsOf(const Vehicle& car) {
        if (car.walls() == nullptr || car.walls()->faces().empty())
            return std::nullopt;
        return WallsLink(*car.walls());
    }

    /// What the program says each step, as the trial's bridge read it: where the car is (another car may have
    /// shoved it), the air and the road, the damage, the dials; then the driver's hands
    VehicleInputs take(const Vehicle& car, const DriverInput& input) {
        VehiclePhysics& v = car_;
        const VehicleState& s = car.state();
        v.position = {s.position.x, s.position.y, s.position.z};
        v.quaternion = {s.orientation.x, s.orientation.y, s.orientation.z, s.orientation.w};
        v.velocity = {s.velocity.x, s.velocity.y, s.velocity.z};
        v.angularVelocity = {s.turning.x, s.turning.y, s.turning.z};
        v.gear = s.drive.gear;
        // Set by the program since the last step (carried in the pit lane, put back): as the trial's bridge
        // didn't. Otherwise what V4 itself left there
        v.engineOmega = s.drive.engineSpeed;
        for (std::size_t i = 0; i < 4; i++) {
            v.wheels[i].omega = s.wheels[i].spin;
            v.wheels[i].hubY = s.wheels[i].hubHeight;
        }
        // Filled in the pits or at the line
        if (car.car().hybrid && s.drive.battery != shownBattery_ && car.car().hybrid->capacity > 0.0)
            setCharge(s.drive.battery / car.car().hybrid->capacity);
        if (car.car().aero.flaps)
            v.flapsFromOutside = s.flaps.open;
        if (car.fuel() != v.fuelMassKg())
            v.setFuelMass(car.fuel());
        const Surroundings& around = car.surroundings;
        v.airDensity = around.airDensity;
        v.ambientC = around.air;
        v.trackTempC = around.road;
        v.baseTrackTempC = v.trackTempC;
        v.windWorld = {around.wind.x, around.wind.y, around.wind.z};
        v.wheelWaterMm = around.waterUnder;
        v.waterMm = around.water;
        v.wetness = around.wetness;
        v.wheelEvoGrip = around.roadGrip;
        v.wheelMarbleLevel = around.marbles;
        // As upstream has it (`share_of_best`): a V4 tyre's dry grip is that of a road with all its rubber.
        // Exactly 1 is a road whose rubber nobody counts
        for (std::size_t k = 0; k < 4; k++)
            if (v.wheelEvoGrip[k] != 1.0)
                v.wheelEvoGrip[k] = rmin(v.wheelEvoGrip[k] / bestGrip(v.wheelWetness(k)), 1.0);
        const VehicleDamage& damage = car.damage;
        v.damageGrip = damage.grip;
        v.damageToeRad = damage.toe;
        v.damagePowerMult = damage.power;
        const double front = around.wakeFrontDownforce * damage.frontDownforce;
        const double rear = around.wakeRearDownforce * damage.rearDownforce;
        AeroWakeState wake;
        wake.dragMultiplier = around.wakeDrag * damage.drag;
        wake.frontDownforceMultiplier = front;
        wake.rearDownforceMultiplier = rear;
        wake.totalDownforceMultiplier = 0.5 * (front + rear);
        wake.copFrontShiftPct = 0.0;
        wake.wakeIntensity = 0.0;
        wake.sprayIntensity = around.spray;
        v.setAeroWakeState(wake, around.wakeDrag, damage.drag);
        const VehicleSetup& setup = car.setup;
        v.ebbUser = setup.brakeShareSteps;
        if (setup.brakeMigration)
            v.liveBrakeMigrationAmount = *setup.brakeMigration;
        v.engineMap = setup.engineMap;
        v.autoClutch = setup.automaticClutch;
        v.autoShift = setup.automaticGearbox;
        v.realism.tyreWearScale = car.realism.tyreWear;
        v.realism.thermalGripScale = car.realism.tyreHeat;
        v.realism.wetSeverity = car.realism.wet;
        v.inRace = car.racing;
        v.aiKickdown = car.kickdown;
        VehicleInputs hands;
        hands.throttle = input.throttle;
        hands.brake = input.brake;
        hands.clutch = input.clutch;
        hands.handbrake = input.handbrake;
        hands.steer = input.steer;
        hands.ignitionCut = input.ignition;
        hands.brakeWheelScale = input.brakes;
        hands.shiftUp = input.shiftUp;
        hands.shiftDown = input.shiftDown;
        hands.neutral = input.neutral;
        if (input.select != 0)
            hands.selectGear = static_cast<std::int8_t>(input.select);
        return hands;
    }

    VehiclePhysics car_;
    SlotGarage garage_;
    std::array<std::size_t, kCompoundSlots> fitted_;
    OwnControls own_;
    double shownBattery_ = -1.0;
};

} // namespace

std::unique_ptr<OtherPhysics> v4PhysicsFor(const CarData& car, bool player) {
    if (!car.v4Registration) {
        if (player)
            std::fprintf(stderr, "Physics: %s has no registration for V4: it drives on V3\n",
                         car.name.c_str());
        return nullptr;
    }
    try {
        // Spawned as the trial's bridge spawned it: on level ground at the origin, on soft tyres; `place`
        // puts it where the program wants it
        SpawnInputs inputs;
        inputs.car = readRegisteredCar(nlohmann::json::parse(*car.v4Registration));
        inputs.tyres.compound = CompoundSlot::Soft;
        FlatGround level;
        SpawnedCar spawned = spawnCar(inputs, level);
        spawned.vehicle.aiLitePhysics = !player;
        auto made = std::make_unique<V4Car>(std::move(spawned), car);
        if (player) {
            const OwnControls controls(car.controls, car.chassis.steeringRatio);
            for (const std::string& missing : controls.missing())
                std::fprintf(stderr, "Physics: V4 has no %s: %s drives without it\n", missing.c_str(),
                             car.name.c_str());
            std::fprintf(stderr, "Physics: %s drives on V4\n", car.name.c_str());
        }
        return made;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Physics: V4 refuses %s, which drives on V3: %s\n", car.name.c_str(),
                     error.what());
        return nullptr;
    }
}

} // namespace lcd::v4
