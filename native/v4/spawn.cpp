// Upstream's `world.rs` (`registered_car_of_json`, `SetupBase`, `apply_chassis_setup`, `spawn_car`),
// `world/settled.rs` (`SettledCar::new`), `session.rs` (`TyreChoice`, `apply_low_grip`,
// `RaceSession::apply_to`), `circuit.rs` (`CircuitRules::apply_to` without a circuit), `energy_rules.rs`
// (`EnergyRules::at_spawn`) and lc-sim's `GarageTables`
#include "v4/spawn.hpp"

#include "core/jsmath.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace lcd::v4 {

namespace {

using Json = nlohmann::json;

/// A car at rest under this (m/s) starts standing
constexpr double kAtRestMs = 0.5;

[[noreturn]] void refuse(const std::string& why) {
    throw std::runtime_error(why);
}

void onlyKnown(const Json& o, const std::string& what, std::initializer_list<const char*> keys) {
    for (const auto& [k, value] : o.items()) {
        bool known = false;
        for (const char* key : keys) {
            known = known || k == key;
        }
        if (!known) {
            refuse(what + ": no field \"" + k + "\"");
        }
    }
}

bool absent(const Json& o, const char* key) {
    return !o.contains(key) || o[key].is_null();
}

/// A finite number of `o`, or none where it is absent or null
std::optional<double> optionalNumber(const Json& o, const char* key, const std::string& what) {
    if (absent(o, key)) {
        return std::nullopt;
    }
    const Json& x = o[key];
    if (!x.is_number() || !std::isfinite(x.get<double>())) {
        refuse(what + " " + key + " is not a finite number");
    }
    return x.get<double>();
}

double number(const Json& o, const char* key, const std::string& what) {
    if (!o.contains(key) || !o[key].is_number() || !std::isfinite(o[key].get<double>())) {
        refuse(what + ": " + key + " is not a number");
    }
    return o[key].get<double>();
}

/// lc-ai's `js::clamp`: `min(hi, max(lo, v))`
double jsClamp(double v, double lo, double hi) {
    return js::min(hi, js::max(lo, v));
}

double pct(double p) {
    return 1.0 + p / 100.0;
}

std::optional<TyreConstruction> constructionNamed(const std::string& name) {
    if (name == "radialSlick") {
        return TyreConstruction::RadialSlick;
    }
    if (name == "biasSlick") {
        return TyreConstruction::BiasSlick;
    }
    if (name == "f1Slick") {
        return TyreConstruction::F1Slick;
    }
    if (name == "treaded") {
        return TyreConstruction::Treaded;
    }
    return std::nullopt;
}

} // namespace

double GarageTables::startingFuelKg(double fuelDeltaKg) const {
    const double delta = std::isfinite(fuelDeltaKg) ? fuelDeltaKg : 0.0;
    return js::max(fuelMinKg, js::min(fuelMaxKg, fuelDefaultKg + delta));
}

GarageTables readGarageTables(const Json& garage) {
    if (!garage.is_object()) {
        refuse("garage is not an object");
    }
    onlyKnown(garage, "garage",
              {"wing_click_deg", "fuel_default_kg", "fuel_kg", "fuel_min_kg", "fuel_max_kg",
               "steer_ratio_base", "steer_ratio", "static_toe_deg", "cockpit_diff"});
    const auto pair = [&](const char* key) -> std::optional<std::array<double, 2>> {
        if (absent(garage, key)) {
            return std::nullopt;
        }
        const Json& a = garage[key];
        if (!a.is_array() || a.size() != 2) {
            refuse(std::string("garage ") + key + " is not [front, rear]");
        }
        const auto finite = [](const Json& x) { return x.is_number() && std::isfinite(x.get<double>()); };
        if (!finite(a[0]) || !finite(a[1])) {
            refuse(std::string("garage ") + key + " is not two finite numbers");
        }
        return std::array<double, 2>{a[0].get<double>(), a[1].get<double>()};
    };
    const GarageTables d;
    GarageTables t;
    const auto fuelDefault = optionalNumber(garage, "fuel_default_kg", "garage");
    t.fuelDefaultKg =
        fuelDefault ? *fuelDefault : optionalNumber(garage, "fuel_kg", "garage").value_or(d.fuelDefaultKg);
    const auto fuelMin = optionalNumber(garage, "fuel_min_kg", "garage");
    t.fuelMinKg = fuelMin ? *fuelMin : js::min(d.fuelMinKg, t.fuelDefaultKg);
    const auto fuelMax = optionalNumber(garage, "fuel_max_kg", "garage");
    t.fuelMaxKg = fuelMax ? *fuelMax : js::max(d.fuelMaxKg, t.fuelDefaultKg);
    if (!(0.0 <= t.fuelMinKg && t.fuelMinKg <= t.fuelDefaultKg && t.fuelDefaultKg <= t.fuelMaxKg)) {
        refuse("garage fuel " + std::to_string(t.fuelMinKg) + " <= " + std::to_string(t.fuelDefaultKg) +
               " <= " + std::to_string(t.fuelMaxKg) + " kg does not hold");
    }
    const auto ratio = optionalNumber(garage, "steer_ratio_base", "garage");
    t.steerRatioBase =
        ratio ? *ratio : optionalNumber(garage, "steer_ratio", "garage").value_or(d.steerRatioBase);
    if (t.steerRatioBase <= 0.0) {
        refuse("garage steering ratio " + std::to_string(t.steerRatioBase) + " is not positive");
    }
    if (!absent(garage, "cockpit_diff")) {
        if (!garage["cockpit_diff"].is_boolean()) {
            refuse("garage cockpit_diff is not a bool");
        }
        t.cockpitDiff = garage["cockpit_diff"].get<bool>();
    }
    t.wingClickDeg = pair("wing_click_deg").value_or(d.wingClickDeg);
    t.staticToeDeg = pair("static_toe_deg").value_or(d.staticToeDeg);
    return t;
}

RegisteredCar readRegisteredCar(const Json& registration) {
    RegisteredCar car;
    if (!(registration.is_object() && registration.contains("config") &&
          registration["config"].is_object())) {
        // A bare config
        car.config = readCarConfig(registration);
        return car;
    }
    onlyKnown(registration, "envelope", {"config", "garage", "fuel", "carId", "tyreConstruction"});
    if (!absent(registration, "garage")) {
        car.garage = readGarageTables(registration["garage"]);
    }
    if (!absent(registration, "carId")) {
        const Json& id = registration["carId"];
        if (!id.is_string() || id.get<std::string>().empty()) {
            refuse("carId: not a non-empty string");
        }
        car.carId = id.get<std::string>();
    }
    if (!absent(registration, "tyreConstruction")) {
        const Json& c = registration["tyreConstruction"];
        car.construction = c.is_string() ? constructionNamed(c.get<std::string>()) : std::nullopt;
        if (!car.construction) {
            refuse("tyreConstruction: not one of radialSlick, biasSlick, f1Slick, treaded (" + c.dump() +
                   ")");
        }
    }
    car.config = readCarConfig(registration["config"]);
    return car;
}

SetupBase SetupBase::of(const CarPhysicsConfig& c) {
    const SuspensionsData& sp = c.suspensions;
    const AxleSuspensionData& f = sp.front;
    const AxleSuspensionData& r = sp.rear;
    const DamperControllerData& df = sp.dampersController.front;
    const DamperControllerData& dr = sp.dampersController.rear;
    SetupBase b;
    b.spring = {f.springs.wheelRate, r.springs.wheelRate};
    b.arb = {f.arb, r.arb};
    b.bumpStopRate = {f.bumpStop.rate, r.bumpStop.rate};
    b.bumpStopRange = {f.bumpStop.range, r.bumpStop.range};
    b.maxSteerRad = c.chassis.maxRoadWheelDeg * (std::numbers::pi / 180.0);
    b.brakeTorqueNm = c.brakes.maxTorqueNm;
    b.diffPreloadNm = c.differential.settings.preload;
    b.diffPower = c.differential.settings.power;
    b.diffCoast = c.differential.settings.coast;
    b.finalDrive = c.gearbox.finalDrive;
    b.awdCentreMaxTorqueNm = c.awd ? c.awd->centre.maxTorqueNm : 0.0;
    b.awdCentreRampNmPerRadS = c.awd ? c.awd->centre.rampNmPerRadS : 0.0;
    b.damper = {df.base, dr.base};
    b.targetHeight = {c.aero.frontTargetHeight, c.aero.rearTargetHeight};
    b.heaveRate = {f.heave.rate, r.heave.rate};
    b.heavePackerGap = {f.heave.packerGap, r.heave.packerGap};
    b.heaveDamper = {df.heave, dr.heave};
    b.cornerPacker = {f.bumpStop.packerGap.value_or(0.0), r.bumpStop.packerGap.value_or(0.0)};
    return b;
}

void applyChassisSetup(VehiclePhysics& v, SlotGarage& g, const ChassisSetup& setup) {
    const ChassisSetup s = clampChassisSetup(setup);
    // A new fuel load goes in now, unless a race's is on board; other changes leave the fuel as it is
    const bool refuel = s.fuelDeltaKg != g.chassis.fuelDeltaKg && !g.raceFuel;
    g.chassis = s;
    if (refuel && g.tables) {
        v.setFuelMass(g.tables->startingFuelKg(s.fuelDeltaKg));
    }
    v.tyreBlankets = s.tyreBlankets == 0.0 ? std::nullopt : std::optional<bool>(s.tyreBlankets > 0.0);
    const SetupBase& b = g.base;
    CarPhysicsConfig& cfg = v.config;
    SuspensionsData& sus = cfg.suspensions;
    const std::array<std::array<double, 5>, 2> corners{{
        {s.springFrontPct, s.arbFrontPct, s.bumpStopRateFrontPct, s.bumpStopRangeFrontMm,
         s.cornerPackerFrontMm},
        {s.springRearPct, s.arbRearPct, s.bumpStopRateRearPct, s.bumpStopRangeRearMm, s.cornerPackerRearMm},
    }};
    for (std::size_t i = 0; i < 2; ++i) {
        const auto [springPct, arbPct, stopRatePct, stopRangeMm, packerMm] = corners[i];
        AxleSuspensionData& spec = i == 0 ? sus.front : sus.rear;
        spec.springs.wheelRate = b.spring[i] * pct(springPct);
        // A bar is only taken off altogether (−100 %) on a car whose data allows it
        const double floor = spec.allowNoArb == true ? -100.0 : -50.0;
        spec.arb = b.arb[i] * pct(js::max(floor, arbPct));
        spec.bumpStop.rate = b.bumpStopRate[i] * pct(stopRatePct);
        spec.bumpStop.range = js::max(0.002, b.bumpStopRange[i] + stopRangeMm / 1000.0);
        spec.bumpStop.packerGap = js::max(0.0, b.cornerPacker[i] + packerMm / 1000.0);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        const bool front = i == 0;
        AxleSuspensionData& spec = front ? sus.front : sus.rear;
        DamperControllerData& dc = front ? sus.dampersController.front : sus.dampersController.rear;
        const auto pick = [front](double f, double r) { return front ? f : r; };
        // Third elements, on a car that has them
        if (b.heaveRate[i] > 0.0) {
            spec.heave.rate = b.heaveRate[i] * pct(pick(s.heaveSpringFrontPct, s.heaveSpringRearPct));
            spec.heave.packerGap = js::max(
                0.001, b.heavePackerGap[i] + pick(s.heavePackerFrontMm, s.heavePackerRearMm) / 1000.0);
            const DamperSettingsUnits& bd = b.heaveDamper[i];
            dc.heave.slowBump = bd.slowBump * pct(pick(s.heaveBumpFrontPct, s.heaveBumpRearPct));
            dc.heave.fastBump = bd.fastBump * pct(pick(s.heaveFastBumpFrontPct, s.heaveFastBumpRearPct));
            dc.heave.slowRebound = bd.slowRebound * pct(pick(s.heaveReboundFrontPct, s.heaveReboundRearPct));
            dc.heave.fastRebound =
                bd.fastRebound * pct(pick(s.heaveFastReboundFrontPct, s.heaveFastReboundRearPct));
        }
        const DamperSettingsUnits& bd = b.damper[i];
        dc.base.slowBump = bd.slowBump * pct(pick(s.bumpFrontPct, s.bumpRearPct));
        dc.base.fastBump = bd.fastBump * pct(pick(s.fastBumpFrontPct, s.fastBumpRearPct));
        dc.base.slowRebound = bd.slowRebound * pct(pick(s.reboundFrontPct, s.reboundRearPct));
        dc.base.fastRebound = bd.fastRebound * pct(pick(s.fastReboundFrontPct, s.fastReboundRearPct));
    }
    // A homologated gear set on a car with sets, otherwise the final drive scaled
    if (cfg.gearSets && !cfg.gearSets->empty()) {
        const std::vector<GearSet>& sets = *cfg.gearSets;
        const auto k = static_cast<std::size_t>(
            jsClamp(std::floor(s.gearRatioSet + 0.5), 0.0, static_cast<double>(sets.size() - 1)));
        cfg.gearbox.ratios = sets[k].ratios;
        cfg.gearbox.reverse = sets[k].reverse;
        cfg.gearbox.finalDrive = sets[k].finalDrive;
    } else if (b.finalDrive > 0.0) {
        cfg.gearbox.finalDrive = b.finalDrive * pct(s.finalDrivePct);
    }
    cfg.brakes.maxTorqueNm = b.brakeTorqueNm * pct(s.brakePowerPct);
    cfg.differential.settings.preload = js::max(0.0, b.diffPreloadNm + s.diffPreloadNm);
    if (!(g.tables && g.tables->cockpitDiff)) {
        cfg.differential.settings.power = jsClamp(b.diffPower + s.diffPowerPct / 100.0, 0.04, 1.0);
        cfg.differential.settings.coast = jsClamp(b.diffCoast + s.diffCoastPct / 100.0, 0.04, 1.0);
    }
    if (cfg.awd && b.awdCentreMaxTorqueNm > 0.0) {
        const double scale = jsClamp(pct(s.awdCentreLockPct), 0.2, 2.0);
        cfg.awd->centre.maxTorqueNm = b.awdCentreMaxTorqueNm * scale;
        cfg.awd->centre.rampNmPerRadS = b.awdCentreRampNmPerRadS * scale;
    }
    cfg.aero.frontTargetHeight = b.targetHeight[0] + s.rideHeightFrontMm / 1000.0;
    cfg.aero.rearTargetHeight = b.targetHeight[1] + s.rideHeightRearMm / 1000.0;
    const bool turbo = cfg.engine.turbo.has_value();
    const double coastScale = cfg.performanceModes.rac.coastTorqueScale;
    // The vehicle's own copies of the axles (the TS shares one object between the sim and the vehicle)
    v.axles[0].spec = v.config.suspensions.front;
    v.axles[1].spec = v.config.suspensions.rear;
    v.axles[0].dampers = v.config.suspensions.dampersController.front;
    v.axles[1].dampers = v.config.suspensions.dampersController.rear;
    const double deg = std::numbers::pi / 180.0;
    const std::array<double, 2> toe0 = g.tables ? g.tables->staticToeDeg : std::array<double, 2>{0.0, 0.0};
    v.staticToeRad = PerAxle{(toe0[0] + s.toeFrontDeg) * deg, (toe0[1] + s.toeRearDeg) * deg};
    v.setFrontCasterDeltaDeg(s.casterFrontDeg);
    v.setTrackWidthDeltaM(s.trackWidthFrontMm / 1000.0, s.trackWidthRearMm / 1000.0);
    v.setChassisTorsionScale(pct(s.chassisTorsionPct));
    v.setV4SuspensionSetup({s.heaveInerterFrontPct, s.heaveInerterRearPct},
                           {s.damperKneeFrontPct, s.damperKneeRearPct});
    v.setV4DrivelineSetup(s.diffRampPowerDeg, s.diffRampCoastDeg);
    v.setV4WingClicks(s.frontWingClicks, s.rearWingClicks);
    v.turboWastegateScale = turbo ? jsClamp(pct(s.turboBoostPct), 0.4, 1.0) : 1.0;
    // Never past the engine's whole overrun
    v.engineBrakingScale = js::min(pct(s.engineBrakingPct), 1.0 / js::min(1.0, coastScale));
    v.brakeDuctScale =
        PerAxle{js::max(0.3, 1.0 + s.brakeDuctFront * 0.18), js::max(0.3, 1.0 + s.brakeDuctRear * 0.18)};
    v.coolingSteps = CoolingSteps{s.brakeDuctFront, s.brakeDuctRear, s.radiatorTapeSteps};
    if (g.tables) {
        const double ratio = g.tables->steerRatioBase;
        v.maxSteerRad = (g.base.maxSteerRad * ratio) / (ratio + s.steerRatioDelta);
    }
    // The mean change lifts the whole body; the difference is rake
    v.rideHeightOffsetM = (s.rideHeightFrontMm + s.rideHeightRearMm) / 2000.0;
    v.refreshStaticGeometry();
}

TyreChoice TyreChoice::fromJson(const Json& o) {
    if (!o.is_object()) {
        refuse("tyres: not an object");
    }
    onlyKnown(o, "tyres", {"compound", "coldGarageStart", "coldPressurePsi", "camberDeg"});
    TyreChoice t;
    if (!absent(o, "compound")) {
        const Json& c = o["compound"];
        const std::string name = c.is_string() ? c.get<std::string>() : std::string();
        if (name == "supersoft") {
            t.compound = CompoundSlot::Supersoft;
        } else if (name == "soft") {
            t.compound = CompoundSlot::Soft;
        } else if (name == "medium") {
            t.compound = CompoundSlot::Medium;
        } else if (name == "hard") {
            t.compound = CompoundSlot::Hard;
        } else if (name == "intermediate") {
            t.compound = CompoundSlot::Intermediate;
        } else if (name == "wet") {
            t.compound = CompoundSlot::Wet;
        } else {
            refuse("tyres: compound is not supersoft, soft, medium, hard, intermediate or wet");
        }
    }
    if (!absent(o, "coldPressurePsi")) {
        const Json& p = o["coldPressurePsi"];
        if (!p.is_object()) {
            refuse("tyres: coldPressurePsi is not {fl, fr, rl, rr}");
        }
        onlyKnown(p, "tyres: coldPressurePsi", {"fl", "fr", "rl", "rr"});
        std::array<double, 4> psi{};
        const std::array<const char*, 4> keys{"fl", "fr", "rl", "rr"};
        for (std::size_t i = 0; i < 4; ++i) {
            psi[i] = number(p, keys[i], "tyres: coldPressurePsi");
            if (psi[i] <= 0.0) {
                refuse(std::string("tyres: coldPressurePsi.") + keys[i] + " is not > 0");
            }
        }
        t.coldPsi = psi;
    }
    if (!absent(o, "camberDeg")) {
        const Json& c = o["camberDeg"];
        if (!c.is_object()) {
            refuse("tyres: camberDeg is not {front, rear}");
        }
        onlyKnown(c, "tyres: camberDeg", {"front", "rear"});
        t.camberDeg = std::array<double, 2>{number(c, "front", "tyres: camberDeg"),
                                            number(c, "rear", "tyres: camberDeg")};
    }
    if (!absent(o, "coldGarageStart")) {
        if (!o["coldGarageStart"].is_boolean()) {
            refuse("tyres: coldGarageStart is not a bool");
        }
        t.coldGarageStart = o["coldGarageStart"].get<bool>();
    }
    return t;
}

void TyreChoice::applyCamber(VehiclePhysics& v) const {
    if (camberDeg) {
        v.config.suspensions.front.staticCamber = (*camberDeg)[0];
        v.config.suspensions.rear.staticCamber = (*camberDeg)[1];
        v.axles[0].spec.staticCamber = (*camberDeg)[0];
        v.axles[1].spec.staticCamber = (*camberDeg)[1];
    }
}

void TyreChoice::applyColdPressures(VehiclePhysics& v) const {
    if (coldPsi) {
        for (WheelState& w : v.wheels) {
            w.coldPressurePsi = w.isFront ? (w.isLeft ? (*coldPsi)[0] : (*coldPsi)[1])
                                          : (w.isLeft ? (*coldPsi)[2] : (*coldPsi)[3]);
        }
        v.refreshTyrePressures();
    }
}

SpawnedCar spawnCar(const SpawnInputs& i, Ground& ground) {
    CarPhysicsConfig config = i.car.config;
    GarageTables tables = i.car.garage;
    const std::optional<std::string>& id = i.car.carId;
    // V4's own wheelbase, suspension points, mass, grip and brake torque for a measured car, before the
    // garage and the car are built on the config
    if (id) {
        calibration::applyWheelbase(*id, config);
        calibration::applyTrackWidths(*id, config);
        calibration::applyHardpoints(*id, config);
        calibration::applyMass(*id, config);
        calibration::applyGripAndBrakes(*id, config);
        // Its own static toe where its registration gives none, under the garage's changes to it
        if (tables.staticToeDeg == std::array<double, 2>{0.0, 0.0}) {
            if (const auto toe = calibration::staticToeDeg(*id)) {
                tables.staticToeDeg = *toe;
            }
        }
    }
    SlotGarage g{SetupBase::of(config), tables, ChassisSetup{}, false};
    VehiclePhysicsOptions options;
    options.config = std::move(config);
    if (i.airDensity) {
        options.airDensity = *i.airDensity;
    }
    // The place's compound, else the one V4 starts the car on
    options.compound =
        compoundForSlot(options.config, i.tyres.compound.value_or(v4StartSlot(options.config)));
    SpawnedCar out{VehiclePhysics(std::move(options)), std::move(g)};
    VehiclePhysics& v = out.vehicle;
    v.waterMm = i.waterMm;
    v.realism = i.realism;
    if (i.windXz != std::array<double, 2>{0.0, 0.0}) {
        v.windWorld = Vec3{i.windXz[0], 0.0, i.windXz[1]};
    }
    v.coldGarageStart = i.tyres.coldGarageStart;
    i.tyres.applyCamber(v);
    v.setFuelMass(tables.startingFuelKg(0.0));
    v.setV4WingClickDeg(tables.wingClickDeg);
    v.setV4AeroPackageDeg(i.packageDeg);
    applyChassisSetup(v, out.garage, i.setup);
    // No circuit's rules yet (`CircuitRules::apply_to(None, ...)`)
    v.drsFitted = false;
    v.drsFlaps = i.overtaking == OvertakingRules::DrsRear ? DrsFlaps::Rear : DrsFlaps::FrontRear;
    v.drsGatedByDetection = i.overtaking == OvertakingRules::DrsRear;
    v.drsZones.clear();
    v.straightZones.clear();
    v.drsArmedZones.clear();
    v.lastDrsZone.reset();
    v.drsQueue.reset();
    v.flapStretchCache.reset();
    v.lapLengthM = 0.0;
    v.ersCircuit.reset();
    // Race control's low-grip call, heard (as none) by every car on the 2026 rules
    const bool straight = i.overtaking == OvertakingRules::StraightMode2026;
    v.flapsLowGrip = straight ? std::optional<bool>(false) : std::nullopt;
    v.ersLowGrip = false;
    if (id) {
        for (const auto& [compound, cure] : calibration::cureLaws(*id)) {
            v.setV4Cure(compound, cure);
        }
        v.setV4RideOffsetM(calibration::rideOffsetM(*id).value_or(std::array<double, 2>{0.0, 0.0}));
        v.setV4CamberTrimDeg(calibration::camberTrimDeg(*id).value_or(std::array<double, 2>{0.0, 0.0}));
        const auto solid = calibration::solidRearAxle(*id);
        v.setV4SolidRearAxle(solid ? std::optional<double>(solid->springBase) : std::nullopt);
        v.setV4Underside(calibration::underside(*id));
        v.setV4TyreMassKg(calibration::tyreMassKg(*id));
        v.setV4TyreConstruction(calibration::tyreConstruction(*id));
        v.setV4MassFigures(calibration::massFigures(*id));
        v.setV4DirtyAir(calibration::dirtyAir(*id));
        if (calibration::inertersBanned(*id)) {
            v.banV4Inerters();
        }
        v.v4EngineSizeL = calibration::engineSizeL(*id);
        v.v4UpshiftClutchNm = calibration::upshiftClutchNm(*id);
        v.v4UpshiftClutchS = calibration::upshiftClutchS(*id);
        if (const auto s = calibration::upshiftRampS(*id)) {
            v.v4UpshiftRampS = *s;
        }
        if (const auto share = calibration::diffShare(*id)) {
            v.setV4DiffShare((*share)[0], (*share)[1]);
        }
    }
    if (i.car.construction) {
        v.setV4TyreConstruction(*i.car.construction);
    }
    v.reset(i.x, i.z, i.yawRad, i.speedMs, false, ground, nullptr);
    // What `spawn_car` puts on the settled car: the set's cold pressures, and a cold start spent once the car
    // is out
    i.tyres.applyColdPressures(v);
    v.coldGarageStart = false;
    v.inRace = i.inRace;
    v.ersSession = i.inRace      ? EnergySession::Race
                   : i.timeTrial ? EnergySession::TimeTrial
                                 : EnergySession::Practice;
    // The energy rules at the start, on a car they govern
    if (v.ers2026) {
        if (!(i.speedMs > kAtRestMs) && v.inRace) {
            v.armStandingStart();
        }
        v.ersOutLap = true;
    }
    v.engineWear = i.engineWear;
    return out;
}

} // namespace lcd::v4
