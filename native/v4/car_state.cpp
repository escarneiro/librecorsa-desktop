#include "v4/car_state.hpp"

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"
#include "v4/rust.hpp"
#include "v4/tyre_laws.hpp"

#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace lcd::v4 {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr std::array<PerformanceModeName, 5> kModes{PerformanceModeName::Psh, PerformanceModeName::Rac,
                                                    PerformanceModeName::Bal, PerformanceModeName::Lic,
                                                    PerformanceModeName::Chr};
constexpr std::array<const char*, 4> kWheelNames{"FL", "FR", "RL", "RR"};

Lut lutOf(const LutPoints& points) {
    return Lut(points);
}

std::array<TyreRuntime, 2> tyrePairOf(const TyresCompoundData& data) {
    std::array<TyreRuntime, 2> pair{createTyreRuntime(data, false), createTyreRuntime(data, true)};
    for (auto& rt : pair) {
        if (!rt.brush) {
            // V4 drives brush tyres only: upstream's other tyre is V3's, whose heat this port leaves out
            throw std::invalid_argument("physics V4 drives brush tyres only");
        }
        rt.brush->fullness = 0.0;
        const auto& curve = rt.data.thermalData.v4ThermalPerformanceCurve;
        if (!curve || curve->empty()) {
            continue;
        }
        bool fine = true;
        for (const auto& p : *curve) {
            fine = fine && std::isfinite(p[0]) && std::isfinite(p[1]) && p[1] > 0.0;
        }
        if (fine) {
            rt.thermal = Lut(*curve);
            rt.peakWindowC = gripCurvePeakWindowC(*curve);
        }
    }
    return pair;
}

WheelState makeWheel(std::size_t i, const CarPhysicsConfig& cfg, double a, double b, double ffbTrail,
                     double startC, BrakeCompoundKind compound) {
    const auto& ch = cfg.chassis;
    const auto& susp = cfg.suspensions;
    const double tf = ch.trackWidthFront * 0.5;
    const double tr = ch.trackWidthRear * 0.5;
    const bool isFront = i < 2;
    const bool isLeft = i % 2 == 0;
    const double x = (isLeft ? 1.0 : -1.0) * (isFront ? tf : tr);
    const double thickness = cfg.brakes.discThicknessMm ? (isFront ? cfg.brakes.discThicknessMm->front
                                                                   : cfg.brakes.discThicknessMm->rear)
                                                        : defaultDiscThicknessMm(compound, isFront);
    std::optional<BrakePadMuCurve> pad;
    if (cfg.brakes.padMuCurve) {
        pad = BrakePadMuCurve(*cfg.brakes.padMuCurve);
    }
    WheelState w;
    w.name = kWheelNames[i];
    w.isFront = isFront;
    w.isLeft = isLeft;
    w.hardpoint = Vec3{x, 0.0, isFront ? a : -b};
    w.contactY = kNaN;
    w.bumpStopTravel = isFront ? susp.front.bumpStop.range : susp.rear.bumpStop.range;
    w.kerbHit = KerbHitState{};
    w.twistSteerRad = kNaN;
    w.casterTrailM = ffbTrail;
    w.scrubRadiusM = isFront ? 0.014 : 0.01;
    w.peakBrakeSlipRatio = 0.1;
    w.peakDriveSlipRatio = 0.1;
    w.nominalPeakBrakeSlip = 0.1;
    w.nominalPeakDriveSlip = 0.1;
    w.gripState = 1.0;
    w.thermalGrip = 1.0;
    w.conditionGrip = 1.0;
    w.surfaceTempC = 70.0;
    w.coreTempC = 70.0;
    w.bandTempsC = {70.0, 70.0, 70.0};
    w.bandCarcassTempsC = {70.0, 70.0, 70.0};
    w.bandCoreTempsC = {70.0, 70.0, 70.0};
    w.bandLoadShares = {1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};
    w.rimTempC = 70.0;
    w.gasTempC = 70.0;
    w.circumferentialTempsC.fill(70.0F);
    w.bandWearGrip = {1.0, 1.0, 1.0};
    w.bandHeatGrip = {1.0, 1.0, 1.0};
    w.brakeDisc = createBrakeDiscState(startC, compound, pad, thickness);
    return w;
}

std::optional<double> jsIndex(const std::vector<double>& arr, double i) {
    if (!(i >= 0.0 && i - std::trunc(i) == 0.0)) {
        return std::nullopt;
    }
    const auto k = static_cast<std::size_t>(i);
    if (k >= arr.size()) {
        return std::nullopt;
    }
    return arr[k];
}

std::optional<BrakePadMuCurve> padOf(const CarPhysicsConfig& cfg) {
    if (cfg.brakes.padMuCurve) {
        return BrakePadMuCurve(*cfg.brakes.padMuCurve);
    }
    return std::nullopt;
}

} // namespace

std::size_t modeIndex(PerformanceModeName m) {
    switch (m) {
    case PerformanceModeName::Psh:
        return 0;
    case PerformanceModeName::Rac:
        return 1;
    case PerformanceModeName::Bal:
        return 2;
    case PerformanceModeName::Lic:
        return 3;
    case PerformanceModeName::Chr:
        return 4;
    }
    return 1;
}

SalisburyDiff SalisburyCache::get(const DrivelineV4Params& params, const std::array<double, 6>& inputs) {
    const std::array<std::uint64_t, 7> key{
        std::bit_cast<std::uint64_t>(inputs[0]),     std::bit_cast<std::uint64_t>(inputs[1]),
        std::bit_cast<std::uint64_t>(inputs[2]),     std::bit_cast<std::uint64_t>(inputs[3]),
        std::bit_cast<std::uint64_t>(inputs[4]),     std::bit_cast<std::uint64_t>(inputs[5]),
        std::bit_cast<std::uint64_t>(params.iFlange)};
    if (diff_ && key_ == key) {
        return *diff_;
    }
    const SalisburyDiff d =
        params.salisbury(inputs[0], inputs[1], inputs[2], inputs[3], inputs[4], inputs[5]);
    key_ = key;
    diff_ = d;
    return d;
}

double EngineHealth::powerShare() const {
    return failed ? 0.0 : 1.0 - powerLoss;
}

VehiclePhysics::VehiclePhysics(VehiclePhysicsOptions options) : config(std::move(options.config)) {
    const auto& cfg = config;
    const PhysicsTyreCompound startCompound = options.compound.value_or(cfg.compoundSlots.soft);
    performanceMode = options.performanceMode.value_or(PerformanceModeName::Rac);
    airDensity = options.airDensity.value_or(cfg.aero.airDensity);
    ambientC = options.ambientC.value_or(27.0);
    trackTempC = options.trackTempC.value_or(41.0);
    baseTrackTempC = trackTempC;
    const auto& ch = cfg.chassis;
    totalMassKg = ch.totalMassKg;
    sprungMassKg = ch.totalMassKg - 2.0 * ch.unsprungMassFront - 2.0 * ch.unsprungMassRear;
    wheelbaseM = ch.wheelbase;
    cgToFrontM = ch.wheelbase * (1.0 - ch.frontWeightFraction);
    cgToRearM = ch.wheelbase * ch.frontWeightFraction;
    maxSteerRad = ch.maxRoadWheelDeg * kDeg2Rad;
    const auto& gears = cfg.gearbox.gears;
    autoShiftSchedule.upshiftRpm = gears.upshiftRpm;
    autoShiftSchedule.limiterRpm = gears.redlineRpm;
    autoShiftSchedule.downshiftRpm = gears.downshiftRpm;
    autoShiftSchedule.lugRpm = kAutoLugShare * gears.downshiftRpm;
    autoShiftSchedule.downshiftMarginRpm = 300.0;
    autoShiftSchedule.upshiftMaxBrake = kInf;
    autoShiftSchedule.liftThrottle = 0.0;
    autoShiftSchedule.downshiftHoldS = kAutoDownshiftHoldS;
    if (gears.brakeDownshiftRpm) {
        autoShiftSchedule.brakeDownshift =
            BrakeDownshift{*gears.brakeDownshiftRpm, kAutoBrakeDownshiftPedal, kAutoBrakeDownshiftGapS};
    }
    autoShiftSchedule.upshiftWhileSpinning = gears.spinUpshift == true;
    steerComplianceRadPerN = (ch.steerComplianceDegPerKn.value_or(0.0) * kDeg2Rad) / 1000.0;
    ffbMechanicalTrailM = ch.ffbMechanicalTrailM.value_or(kDefaultFfbMechanicalTrailM);
    ffbReferenceNm = ch.ffbReferenceNm.value_or(kFfbReferenceNm);
    brakeCompound = cfg.brakes.discMaterial.value_or(BrakeCompoundKind::CarbonCeramic);
    brakeStartTempC = cfg.brakes.discStartTempC.value_or(380.0);
    const bool frontDriven = cfg.drivenAxle == DrivenAxle::Front;
    drivenWheels = frontDriven ? std::array<std::size_t, 2>{0, 1} : std::array<std::size_t, 2>{2, 3};
    if (cfg.awd) {
        coupledWheels = frontDriven ? std::array<std::size_t, 2>{2, 3} : std::array<std::size_t, 2>{0, 1};
    }
    eAxleWheels = frontDriven ? std::array<std::size_t, 2>{2, 3} : std::array<std::size_t, 2>{0, 1};
    eAxleVectoring = clampTs(cfg.eAxle && cfg.eAxle->vectoring ? *cfg.eAxle->vectoring : 0.0, 0.0, 1.0);
    if (cfg.eAxle && cfg.eAxle->battery) {
        eAxleBatteryJ = cfg.eAxle->battery->dischargeS * lutPeakPowerW(cfg.eAxle->torqueLut);
    }
    if (cfg.electricDrive) {
        for (const auto& m : cfg.electricDrive->modes) {
            DeliveryLuts d;
            if (m.crank) {
                for (const auto& st : *m.crank) {
                    d.crank.push_back(lutOf(st.lut));
                }
            }
            if (m.axle) {
                for (const auto& st : *m.axle) {
                    d.axle.push_back(lutOf(st.lut));
                }
            }
            deliveryLuts.push_back(std::move(d));
        }
        const auto& ed = *cfg.electricDrive;
        const double i = clampTs(js::round(ed.defaultMode), 0.0, static_cast<double>(ed.modes.size()) - 1.0);
        electricDriveMode = std::isnan(i) ? 0 : static_cast<std::size_t>(i);
    }
    drivenPairs.push_back(drivenWheels);
    if (coupledWheels) {
        drivenPairs.push_back(*coupledWheels);
    }
    for (const auto& p : drivenPairs) {
        allDrivenWheels.push_back(p[0]);
        allDrivenWheels.push_back(p[1]);
    }
    dryInertiaBody = Vec3{ch.inertia.pitch, ch.inertia.yaw, ch.inertia.roll};
    frontSteerJacking = cfg.suspensions.front.steerJacking == true;
    const auto& tor = ch.chassisTorsion;
    baseTorsionK = tor ? tor->torsionalStiffnessNmPerDeg * kRad2Deg : 0.0;
    baseTorsionC = tor ? tor->torsionalDampingNmsPerDeg * kRad2Deg : 0.0;
    if (baseTorsionK <= 0.0) {
        // A chassis always twists: the class's stiffness where the car's data gives none
        bool heave = false;
        for (const auto* a : {&cfg.suspensions.front, &cfg.suspensions.rear}) {
            heave = heave || (suspensionSupportsHeave(a->kind) && a->heave.rate > 0.0);
        }
        baseTorsionK = defaultTorsionNmPerDeg(heave) * kRad2Deg;
        baseTorsionC = baseTorsionK * kTorsionDampingPerStiffnessS;
    }
    torsionK = baseTorsionK;
    torsionC = baseTorsionC;
    torsionFrontShare =
        clampTs(tor && tor->frontRollInertiaShare ? *tor->frontRollInertiaShare : 0.46, 0.2, 0.8);
    torsionMaxRad = (tor && tor->maxTwistDeg ? *tor->maxTwistDeg : 2.5) * kDeg2Rad;
    if (!cfg.electricDrive && cfg.hybridDials) {
        const auto& d = *cfg.hybridDials;
        motorDeployKw = jsIndex(d.deployStepsKw, d.defaultDeployIndex);
        regenKw = jsIndex(d.regenStepsKw, d.defaultRegenIndex);
    }
    coolantModel = cfg.aero.cooling.has_value();
    double peakKw = 1.0;
    for (const auto& p : cfg.engine.powerCurve) {
        peakKw = js::max(peakKw, p[1]);
    }
    peakEnginePowerW = peakKw * 1000.0;
    staticRakeDeg =
        exact::asin((cfg.aero.rearTargetHeight - cfg.aero.frontTargetHeight) / ch.wheelbase) * kRad2Deg;
    const auto& susp = cfg.suspensions;
    const auto mkAxle = [](const AxleSuspensionData& spec, const DamperControllerData& dampers, double mass,
                           double inertia) {
        AxleRuntime a;
        a.spec = spec;
        a.dampers = dampers;
        a.heaveActive = suspensionSupportsHeave(spec.kind);
        a.heaveFreeM = spec.heave.gap;
        a.unsprungMass = mass;
        a.wheelInertia = inertia;
        return a;
    };
    axles = {mkAxle(susp.front, susp.dampersController.front, ch.unsprungMassFront, ch.wheelInertiaFront),
             mkAxle(susp.rear, susp.dampersController.rear, ch.unsprungMassRear, ch.wheelInertiaRear)};
    for (const auto& spec : cfg.aero.wings) {
        WingRuntime w;
        w.spec = spec;
        w.aoaCl = lutOf(spec.lutAoaCl);
        w.aoaCd = lutOf(spec.lutAoaCd);
        w.ghCl = lutOf(spec.lutGhClMult);
        w.ghCd = lutOf(spec.lutGhCdMult);
        if (spec.lutYawClMult) {
            w.yawCl = lutOf(*spec.lutYawClMult);
        }
        if (spec.lutYawCdMult) {
            w.yawCd = lutOf(*spec.lutYawCdMult);
        }
        wings.push_back(std::move(w));
        dragAtElements = dragAtElements || spec.dragY.has_value();
    }
    wingAeroLag = createWingAeroLagState(wings.size());
    aeroSideParams = resolveAeroSideForceParams(cfg.aero, ch);
    extraTurboBoosts.assign(cfg.engine.extraTurbos ? cfg.engine.extraTurbos->size() : 0, 0.0);
    const auto& modes = cfg.performanceModes;
    luts.power = lutOf(cfg.engine.powerCurve);
    luts.coast = lutOf(cfg.engine.coastCurve);
    luts.throttle = lutOf(cfg.engine.throttleResponseCurve);
    luts.mgukDeploy = lutOf(cfg.ers.torqueLut);
    luts.mgukHarvest = lutOf(cfg.ers.coastLut);
    luts.deployVsGear = lutOf(cfg.ers.deployVsGear.value_or(LutPoints{{0.0, 1.0}, {1.0, 1.0}}));
    if (cfg.engine.torqueByGear) {
        luts.torqueByGear = lutOf(*cfg.engine.torqueByGear);
    }
    if (cfg.awd && cfg.awd->centre.maxTorqueByGear) {
        luts.awdCentreByGear = lutOf(*cfg.awd->centre.maxTorqueByGear);
    }
    if (cfg.eAxle) {
        luts.eAxle = lutOf(cfg.eAxle->torqueLut);
    }
    if (cfg.ers.mguH) {
        luts.mguHHarvest = lutOf(cfg.ers.mguH->harvestCurve);
    }
    if (cfg.engine.outputPowerCap) {
        luts.powerCap = lutOf(cfg.engine.outputPowerCap->curve);
        if (cfg.engine.outputPowerCap->vsSpeedKmh) {
            luts.powerCapVsSpeed = lutOf(*cfg.engine.outputPowerCap->vsSpeedKmh);
        }
    }
    for (std::size_t k = 0; k < 5; ++k) {
        luts.deployVsSpeed[k] = lutOf(modes.get(kModes[k]).deployVsSpeed);
        luts.management[k] = managementLuts(modes.get(kModes[k]));
    }
    if (cfg.aero.rhMap) {
        const auto& rh = *cfg.aero.rhMap;
        mapLuts = MapLuts{lutOf(rh.rollCl), lutOf(rh.rollCd), lutOf(rh.rollBalance),
                          lutOf(rh.yawCl),  lutOf(rh.yawCd),  lutOf(rh.yawBalance)};
    }
    liveBrakeMigrationAmount = cfg.brakes.migration ? cfg.brakes.migration->amount : 0.015;
    diffEntryLevel = cfg.differential.diffEntryLevel.value_or(4.0);
    diffMidLevel = cfg.differential.diffMidLevel.value_or(5.0);
    diffExitLevel = cfg.differential.diffExitLevel.value_or(6.0);
    diffEntryDefault = diffEntryLevel;
    diffExitDefault = diffExitLevel;
    const KinematicsGeometry geometry =
        susp.front.actuation == Actuation::PullRod ? KinematicsGeometry::F1 : KinematicsGeometry::Gt3;
    // An axle whose data states no rocker progression runs its springs as the data gives them
    frontKinOptions.geometry = geometry;
    frontKinOptions.staticCasterTrailM = ffbMechanicalTrailM;
    frontKinOptions.rockerProgressivityPerM = susp.front.rockerProgressivityPerM.value_or(0.0);
    frontKinOptions.isStrut = susp.front.kind == SuspensionType::Strut;
    const auto raw = [](const std::optional<std::vector<Vec3a>>& h) -> std::optional<std::span<const Vec3a>> {
        if (h) {
            return std::span<const Vec3a>(*h);
        }
        return std::nullopt;
    };
    frontSuspHardpointsBase = buildDoubleWishboneHardpoints(raw(susp.front.hardpoints), true,
                                                            susp.front.actuation, frontKinOptions);
    DoubleWishboneOptions rearOptions;
    rearOptions.geometry = geometry;
    rearOptions.staticCasterTrailM = ffbMechanicalTrailM;
    rearOptions.rockerProgressivityPerM = susp.rear.rockerProgressivityPerM.value_or(0.0);
    rearOptions.isStrut = susp.rear.kind == SuspensionType::Strut;
    rearSuspHardpoints =
        buildDoubleWishboneHardpoints(raw(susp.rear.hardpoints), false, susp.rear.actuation, rearOptions);
    frontSuspHardpoints = frontSuspHardpointsBase;
    axleCompliance = {resolveAxleCompliance(susp.front, true), resolveAxleCompliance(susp.rear, false)};
    for (std::size_t i = 0; i < 4; ++i) {
        wheels[i] =
            makeWheel(i, cfg, cgToFrontM, cgToRearM, ffbMechanicalTrailM, brakeStartTempC, brakeCompound);
    }
    const TyresCompoundData* soft = nullptr;
    if (auto it = cfg.tyreCompounds.find(startCompound); it != cfg.tyreCompounds.end()) {
        soft = &it->second;
    } else {
        throw std::invalid_argument("the car has no data for its compound");
    }
    auto tyrePair = tyrePairOf(*soft);
    const double py = cfg.aero.floorOffsetY + 0.2;
    std::optional<BodyPlan> plan;
    if (options.bodyPlan) {
        plan = BodyPlan(*options.bodyPlan);
    } else if (ch.bodyPlan) {
        plan = BodyPlan(*ch.bodyPlan);
    }
    const std::vector<OutlinePoint> outline = bodyOutline(cfg, tyrePair[0].data, plan);
    for (const auto& p : outline) {
        wallProbePoints.push_back(Vec3{p.x, py, p.z});
    }
    wallOutlineRadius = -kInf;
    for (const auto& p : wallProbePoints) {
        wallOutlineRadius = js::max(wallOutlineRadius, jsHypot(p.x, p.z));
    }
    wallOutline = convexHullIndices(outline);
    if (wallOutline.size() > 32) {
        throw std::invalid_argument("a barrier outline of over 32 corners");
    }
    wallQueryRadius = wallOutlineRadius + 0.5;
    drsZones = std::move(options.drsZones);
    straightZones = std::move(options.straightZones);
    lapLengthM = options.lapLengthM.value_or(0.0);
    drsArmedZones.assign(drsZones.size(), false);
    if (cfg.ers.regulations == ErsRegulations::Rules2026) {
        ers2026 = Ers2026Control{};
    }
    ersEnergyJ = cfg.ers.ersMaxCharge;
    turbocharged = cfg.engine.turbo.has_value();
    engineOmega = cfg.engine.idleRpm * kRpm2Rads;
    baseTrackWidthFrontM = ch.trackWidthFront;
    baseTrackWidthRearM = ch.trackWidthRear;
    brakeHydraulics = resolveBrakeHydraulicParams(cfg.brakes);
    brakeRearDuctShare = cfg.brakes.rearDuctShare.value_or(1.0);
    brakeDuctShare = cfg.brakes.ductShare.value_or(1.0);
    {
        const auto& g = cfg.brakes.discGeometry;
        v4IronDiscs = {IronDisc::of(g ? g->front : kDefaultFrontDisc),
                       IronDisc::of(g ? g->rear : kDefaultRearDisc)};
    }
    powerSteering = ch.powerSteering;
    compound = startCompound;
    telemetry.compound = startCompound;
    telemetry.performanceMode = performanceMode;
    telemetry.ersCurrentCharge = ersEnergyJ;
    telemetry.ersMaxCharge = cfg.ers.ersMaxCharge;
    telemetry.ersMaxDeploy = cfg.ers.ersMaxDeploy;
    lastCmdSteerRad = kNaN;
    trackProgress = kNaN;
    aeroWake = kCleanAirWakeState;
    realism = kFullRealism;
    frontKin = AxleKinematicsState{};
    rearKin = AxleKinematicsState{};
    rearKinKey.fill(kNaN);
    plankLog = PlankLog{{}, {}, {}, {kPlankFarM, kPlankFarM, kPlankFarM, kPlankFarM}, 0.0};
    outlineLog.minClearM.fill(kPlankFarM);
    tyreByCompound.emplace_back(startCompound, std::move(tyrePair));
    v4UpshiftRampS = kUpshiftRampS;
    inertiaBody = dryInertiaBody;
    floorOffsetY = cfg.aero.floorOffsetY;
    sinceUpshiftS = kInf;
    sinceDownshiftS = kInf;
    autoShiftIn = AutoShiftInput{};
    setTyreBlanketState();
    computeStaticGeometry();
    dynamicBrakeBias = brakeBias();
    telemetry.brakeBias = dynamicBrakeBias;
    // The 4D aero map is sampled here, with the car, so no step allocates
    if (!config.aero.rhMap) {
        v4Aero.map = std::make_shared<const AeroMap4D>(AeroMap4D::fromConfig(config));
    }
}

void VehiclePhysics::setAiLodTier(std::uint8_t tier) {
    if (!aiLitePhysics) {
        aiLodTier = 1;
        aiFarDetail = false;
        return;
    }
    aiLodTier = tier;
    aiFarDetail = tier >= 2;
}

void VehiclePhysics::setAiPlayerGap(double gapM) {
    if (!aiLitePhysics) {
        return;
    }
    const double far = kAiLiteLevers.farDistanceM;
    aiFarDetail = aiFarDetail ? gapM > far - 50.0 : gapM > far;
    aiLodTier = aiFarDetail ? 2 : 1;
}

std::size_t VehiclePhysics::activeSubsteps() const {
    if (!aiLitePhysics) {
        return kSubsteps;
    }
    return aiFarDetail ? static_cast<std::size_t>(kAiLiteLevers.farSubsteps) : 2;
}

void VehiclePhysics::emit(const VehicleEvent& e) {
    if (eventCount < kEventCapacity) {
        events[eventCount] = e;
        eventCount += 1;
    }
}

double VehiclePhysics::tyreRadiusOf(const WheelState& w) const {
    const auto& t = tyre(w.isFront ? 0 : 1);
    return w.isFront ? t.data.front.radius : t.data.rear.radius;
}

double VehiclePhysics::groundYUnder(const WheelState& w) const {
    if (w.grounded) {
        return w.ground.height;
    }
    return js::min(w.ground.height, w.hubY - tyreRadiusOf(w));
}

double VehiclePhysics::tyreBottomY(const WheelState& w) const {
    const double r0 = tyreRadiusOf(w);
    if (w.grounded && (w.hubY - w.ground.height) * w.ground.normal.y < r0) {
        return w.ground.height;
    }
    return w.hubY - r0;
}

std::size_t VehiclePhysics::tyreRuntimes(PhysicsTyreCompound c) {
    for (std::size_t i = 0; i < tyreByCompound.size(); ++i) {
        if (tyreByCompound[i].first == c) {
            return i;
        }
    }
    auto it = config.tyreCompounds.find(c);
    if (it == config.tyreCompounds.end()) {
        throw std::invalid_argument("the car has no data for the compound");
    }
    auto pair = tyrePairOf(it->second);
    for (const auto& [k, cure] : v4CureByCompound) {
        if (k == c) {
            pair[0].v4Cure = cure;
            pair[1].v4Cure = cure;
            break;
        }
    }
    tyreByCompound.emplace_back(c, std::move(pair));
    return tyreByCompound.size() - 1;
}

double VehiclePhysics::tyreStartTempC(const TyresCompoundData& t) const {
    const auto& p = t.pressureData;
    const bool own = racesOnBlankets(p);
    if (tyreBlankets.value_or(own)) {
        return blanketTempC(t);
    }
    if (p.blanketC.has_value() || own) {
        return coldGarageStart ? ambientC : p.blanketC.value_or(p.coldRefC);
    }
    return p.coldRefC;
}

void VehiclePhysics::setTyreBlanketState() {
    const double discC =
        config.brakes.garageDiscTempC && coldGarageStart ? *config.brakes.garageDiscTempC : brakeStartTempC;
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t axle = wheels[i].isFront ? 0 : 1;
        const auto& rt = tyreByCompound[tyreIndex].second[axle];
        const auto& t = rt.data;
        const double startC = tyreStartTempC(t);
        const double coldPsi = defaultColdPressurePsi(t);
        const double coldRefC = t.pressureData.coldRefC;
        const double stretch = rt.rimGas.carcassVolumeStretchPerPsi;
        double nb = rt.nominalPeakBrakeSlip;
        double nd = rt.nominalPeakDriveSlip;
        if (rt.brush) {
            const double aim = rt.brush->tanPeak0 * rt.brush->forcePeakShare();
            nb = brushPeakBrakeSlipRatio(aim, rt.brush->longStiffnessMult);
            nd = brushPeakDriveSlipRatio(aim, rt.brush->longStiffnessMult);
        }
        plankWearMm = {};
        coolantTempC = 90.0;
        auto& w = wheels[i];
        w.coldPressurePsi = coldPsi;
        w.surfaceTempC = startC;
        w.flashTempC = 0.0;
        w.coreTempC = startC;
        w.bandTempsC = {startC, startC, startC};
        w.bandFlashC = {};
        w.bandCarcassTempsC = {startC, startC, startC};
        w.bandCoreTempsC = {startC, startC, startC};
        w.gasTempC = startC;
        w.rimTempC = startC;
        w.circumferentialTempsC.fill(static_cast<float>(startC));
        w.circumferentialWear.fill(0.0F);
        w.wear = 0.0;
        w.bandWear = {};
        w.bandWearGrip = {1.0, 1.0, 1.0};
        w.bandHeatHistoryKs = {};
        w.bandHeatGrip = {1.0, 1.0, 1.0};
        w.flatSpotSeverity = 0.0;
        w.flatSpotRadiusDropM = 0.0;
        w.grainLevel = 0.0;
        w.blisterLevel = 0.0;
        w.dirtyLevel = 0.0;
        w.nominalPeakBrakeSlip = nb;
        w.nominalPeakDriveSlip = nd;
        w.peakBrakeSlipRatio = nb;
        w.peakDriveSlipRatio = nd;
        w.gripState = 1.0;
        w.conditionGrip = 1.0;
        w.brakePressure = 0.0;
        w.brakeFrictionTorqueNm = 0.0;
        const double thickness = w.brakeDisc.initialThicknessMm;
        resetBrakeDiscState(w.brakeDisc, discC, brakeCompound, padOf(config), thickness);
        w.pressurePsi = tyreGaugePressureOfGas(w.coldPressurePsi, coldRefC, w.gasTempC, stretch);
        v4Heat.corners[i] = TyreHeat::at(startC, discC, w.pressurePsi);
        v4Heat.flat[i].clear();
    }
}

void VehiclePhysics::fitNewTyreSet(PhysicsTyreCompound c) {
    std::array<double, 4> offsetPsi{};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& w = wheels[i];
        offsetPsi[i] = w.coldPressurePsi - defaultColdPressurePsi(tyre(w.isFront ? 0 : 1).data);
    }
    const auto keptPlank = plankWearMm;
    const double keptCoolant = coolantTempC;
    std::array<BrakeDiscState, 4> discs{};
    std::array<std::array<double, 2>, 4> brakes{};
    std::array<std::array<double, 3>, 4> pads{};
    for (std::size_t i = 0; i < 4; ++i) {
        discs[i] = wheels[i].brakeDisc;
        brakes[i] = {wheels[i].brakePressure, wheels[i].brakeFrictionTorqueNm};
        const auto& h = v4Heat.corners[i];
        pads[i] = {h.disc, h.pad, h.padInterface};
    }
    compound = c;
    tyreIndex = tyreRuntimes(c);
    setTyreBlanketState();
    plankWearMm = keptPlank;
    coolantTempC = keptCoolant;
    for (std::size_t i = 0; i < 4; ++i) {
        auto& w = wheels[i];
        w.brakeDisc = discs[i];
        w.brakePressure = brakes[i][0];
        w.brakeFrictionTorqueNm = brakes[i][1];
        w.coldPressurePsi += offsetPsi[i];
        auto& h = v4Heat.corners[i];
        h.disc = pads[i][0];
        h.pad = pads[i][1];
        h.padInterface = pads[i][2];
    }
    refreshTyrePressures();
}

void VehiclePhysics::punctureTyre(std::size_t wheel, double leakPerS) {
    if (wheel < 4) {
        v4Heat.corners[wheel].puncture(leakPerS);
    }
}

void VehiclePhysics::refreshTyrePressures() {
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& rt = tyre(wheels[i].isFront ? 0 : 1);
        const double coldRefC = rt.data.pressureData.coldRefC;
        const double stretch = rt.rimGas.carcassVolumeStretchPerPsi;
        auto& w = wheels[i];
        w.pressurePsi = tyreGaugePressureOfGas(w.coldPressurePsi, coldRefC, w.gasTempC, stretch);
        const double m = v4Heat.corners[i].gasMassRatio;
        w.pressurePsi = js::max(0.0, (w.pressurePsi + kAtmosphericPressurePsi) * m - kAtmosphericPressurePsi);
        v4Heat.corners[i].pressurePsi = w.pressurePsi;
    }
}

void VehiclePhysics::setCompound(PhysicsTyreCompound c) {
    compound = c;
    tyreIndex = tyreRuntimes(c);
    setTyreBlanketState();
}

std::pair<double, std::array<double, 2>> VehiclePhysics::tyreOptimum(std::size_t axle) const {
    const auto& d = tyre(axle).data;
    return {d.pressureData.optimalPsi, d.thermalData.optimalTempC};
}

double VehiclePhysics::tyreWearToCliff() const {
    double most = 0.0;
    for (const auto& w : wheels) {
        const double cliff = tyre(w.isFront ? 0 : 1).wearCliff;
        for (const double bw : w.bandWear) {
            most = js::max(most, bw / cliff);
        }
    }
    return most;
}

void VehiclePhysics::treadEdgesXz(std::size_t i, std::array<double, 4>& out) const {
    const auto& w = wheels[i];
    const auto& geo = w.isFront ? tyre(0).data.front : tyre(1).data.rear;
    const double half = kTreadHalfWidthShare * geo.width;
    const Vec3 tx = Vec3{1.0, 0.0, 0.0}.rotated(quaternion);
    const Vec3 tz = Vec3{0.0, 0.0, 1.0}.rotated(quaternion);
    const double c = exact::cos(w.steerRad);
    const double s = exact::sin(w.steerRad);
    double fx = tz.x * c + tx.x * s;
    double fz = tz.z * c + tx.z * s;
    const double fl = std::sqrt(fx * fx + fz * fz);
    if (fl < 1e-3) {
        fx = -tx.z;
        fz = tx.x;
    } else {
        fx /= fl;
        fz /= fl;
    }
    const Vec3& p = w.hardpointWorld;
    out[0] = p.x + fz * half;
    out[1] = p.z - fx * half;
    out[2] = p.x - fz * half;
    out[3] = p.z + fx * half;
}

void VehiclePhysics::setFuelMass(double kg) {
    const double fuel = std::isfinite(kg) ? js::max(0.0, kg) : 0.0;
    if (fuel == fuelKg) {
        return;
    }
    const auto& ch = config.chassis;
    fuelKg = fuel;
    totalMassKg = ch.totalMassKg + fuel;
    sprungMassKg = totalMassKg - 2.0 * ch.unsprungMassFront - 2.0 * ch.unsprungMassRear;
    refreshV4Mass();
}

void VehiclePhysics::setV4MassFigures(const MassFigures& figures) {
    v4MassFigures = figures;
    computeStaticGeometry();
}

void VehiclePhysics::refreshV4Mass() {
    const auto& ch = config.chassis;
    MassFigures figures = v4MassFigures;
    if (ch.unsprungInertiaAtHubs == true) {
        figures.inertia = InertiaFigure::BodyWithHubYaw;
    }
    const std::array<double, 2> radius{tyre(0).data.front.radius, tyre(1).data.rear.radius};
    v4Mass = massV4(ch, figures, fuelKg, radius, rideHeightOffsetM);
    inertiaBody = Vec3::fromArray(v4Mass.inertia);
}

double VehiclePhysics::staticCornerLoad(bool front) const {
    const auto& ch = config.chassis;
    const double aheadNm = v4Mass.sprung[1] * kG;
    const double tankShiftN = aheadNm / ch.wheelbase;
    const double sprungN =
        sprungMassKg * kG * (front ? ch.frontWeightFraction : 1.0 - ch.frontWeightFraction);
    return 0.5 * (sprungN + (front ? tankShiftN : -tankShiftN)) +
           (front ? ch.unsprungMassFront : ch.unsprungMassRear) * kG;
}

double VehiclePhysics::staticPitchSin() const {
    const auto& aero = config.aero;
    const double built = aero.rhMap ? aero.rhMap->rearPickupY - aero.rhMap->frontPickupY : 0.0;
    return (aero.rearTargetHeight - aero.frontTargetHeight - built) / config.chassis.wheelbase;
}

void VehiclePhysics::computeStaticGeometry() {
    refreshV4Mass();
    v4Susp.params.reset();
    const double sinT = staticPitchSin();
    const double cosT = std::sqrt(1.0 - sinT * sinT);
    const double cgY = config.chassis.cgHeight + rideHeightOffsetM;
    for (std::size_t i = 0; i < 4; ++i) {
        const bool isFront = wheels[i].isFront;
        const std::size_t ai = isFront ? 0 : 1;
        const double r0 = tyreRadiusOf(wheels[i]);
        const double fz = staticCornerLoad(isFront);
        const double rate = tyreVerticalRate(wheels[i]);
        auto& w = wheels[i];
        const double hpY = cgY + w.hardpoint.y * cosT - w.hardpoint.z * sinT;
        const double hubY = r0 - fz / rate;
        w.staticHubDist = (hpY - hubY) / cosT;
        auto& axle = axles[ai];
        const double load = fz - axle.unsprungMass * kG;
        const auto& springs = axle.spec.springs;
        const auto& heave = axle.spec.heave;
        const bool preloaded = axle.heaveActive && heave.rate > 0.0 && heave.gap <= 0.0;
        double lo = 0.0;
        double hi = springDeflectionFor(load, springs);
        for (int k = 0; preloaded && k < 50; ++k) {
            const double mid = 0.5 * (lo + hi);
            if (springForce(mid, springs) + 0.5 * heave.rate * mid > load) {
                hi = mid;
            } else {
                lo = mid;
            }
        }
        w.springPreload = hi;
        axle.heaveFreeM = preloaded ? -hi : heave.gap;
    }
}

double VehiclePhysics::tyreVerticalRate(const WheelState& w) const {
    const auto& t = tyre(w.isFront ? 0 : 1);
    const auto& geo = w.isFront ? t.data.front : t.data.rear;
    const double thermal = tyreCarcassStiffnessFactor(t.data.thermalData, w.coreTempC);
    return t.pressureSpring.evaluate(w.pressurePsi) * geo.verticalRateScale * thermal;
}

void VehiclePhysics::setFrontCasterDeltaDeg(double deltaDeg) {
    v4Susp.params.reset();
    if (!std::isfinite(deltaDeg) || std::abs(deltaDeg) < 1e-6) {
        frontSuspHardpoints = frontSuspHardpointsBase;
        return;
    }
    const auto& b = frontSuspHardpointsBase;
    const double dy = js::max(0.05, b.tyreTop[1] - b.tyreBottom[1]);
    const double kz0 = b.tyreTop[2] - b.tyreBottom[2];
    const double caster0 = exact::atan2(-kz0, dy);
    const double caster1 = clampTs(caster0 + deltaDeg * kDeg2Rad, -10.0 * kDeg2Rad, 30.0 * kDeg2Rad);
    const double dz = -dy * exact::tan(caster1) - kz0;
    const std::array<Vec3a, 8> raw{Vec3a{b.carTopFront[0], b.carTopFront[1], b.carTopFront[2] + dz},
                                   Vec3a{b.carTopRear[0], b.carTopRear[1], b.carTopRear[2] + dz},
                                   b.carBottomFront,
                                   b.carBottomRear,
                                   Vec3a{b.tyreTop[0], b.tyreTop[1], b.tyreTop[2] + dz},
                                   b.tyreBottom,
                                   b.carSteer,
                                   b.tyreSteer};
    frontSuspHardpoints =
        buildDoubleWishboneHardpoints(std::span<const Vec3a>(raw), true, b.actuation, frontKinOptions);
}

void VehiclePhysics::setTrackWidthDeltaM(double frontDeltaM, double rearDeltaM) {
    const double tf = js::max(0.4, baseTrackWidthFrontM + (std::isfinite(frontDeltaM) ? frontDeltaM : 0.0));
    const double tr = js::max(0.4, baseTrackWidthRearM + (std::isfinite(rearDeltaM) ? rearDeltaM : 0.0));
    config.chassis.trackWidthFront = tf;
    config.chassis.trackWidthRear = tr;
    wheels[0].hardpoint.x = tf * 0.5;
    wheels[1].hardpoint.x = -tf * 0.5;
    wheels[2].hardpoint.x = tr * 0.5;
    wheels[3].hardpoint.x = -tr * 0.5;
}

void VehiclePhysics::setV4DirtyAir(std::optional<DirtyAirV4> dirtyAir) {
    if (dirtyAir && dirtyAir->loss10m >= 0.0 && dirtyAir->loss10m <= 1.0 && dirtyAir->decayM > 0.0 &&
        std::isfinite(dirtyAir->decayM)) {
        v4DirtyAir = dirtyAir;
    } else {
        v4DirtyAir.reset();
    }
}

void VehiclePhysics::setV4SuspensionSetup(std::array<double, 2> heaveInerterPct,
                                          std::array<double, 2> damperKneePct) {
    const auto f = [](double x, double lo, double hi) { return clampTs(std::isfinite(x) ? x : 0.0, lo, hi); };
    v4Susp.setup.heaveInerterPct = {f(heaveInerterPct[0], -100.0, 100.0),
                                    f(heaveInerterPct[1], -100.0, 100.0)};
    v4Susp.setup.damperKneePct = {f(damperKneePct[0], -50.0, 100.0), f(damperKneePct[1], -50.0, 100.0)};
}

void VehiclePhysics::setV4Cure(PhysicsTyreCompound c, std::optional<CureParams> cure) {
    std::erase_if(v4CureByCompound, [c](const auto& e) { return e.first == c; });
    if (cure) {
        v4CureByCompound.emplace_back(c, *cure);
    }
    const CureParams law = cure.value_or(CureParams{});
    for (auto& [k, pair] : tyreByCompound) {
        if (k == c) {
            pair[0].v4Cure = law;
            pair[1].v4Cure = law;
        }
    }
}

void VehiclePhysics::setV4RideOffsetM(std::array<double, 2> offsetM) {
    v4RideOffsetM = offsetM;
    v4Susp.params.reset();
}

void VehiclePhysics::setV4SolidRearAxle(std::optional<double> springBase) {
    if (springBase) {
        v4SolidRearAxle = clampTs(std::isfinite(*springBase) ? *springBase : 1.0, 0.0, 1.0);
    } else {
        v4SolidRearAxle.reset();
    }
    rearKinKey.fill(kNaN);
}

void VehiclePhysics::setV4DrivelineSetup(double diffRampPowerDeg, double diffRampCoastDeg) {
    const auto f = [](double x) { return clampTs(std::isfinite(x) ? x : 0.0, -20.0, 20.0); };
    v4Drive.rampDeltaDeg = {f(diffRampPowerDeg), f(diffRampCoastDeg)};
}

void VehiclePhysics::setV4DiffShare(double ramps, double preload) {
    const auto f = [](double x) { return clampTs(std::isfinite(x) ? x : 1.0, 0.0, 1.0); };
    v4DiffShare = {f(ramps), f(preload)};
}

void VehiclePhysics::setV4WingClicks(double frontClicks, double rearClicks) {
    const auto f = [](double x) { return clampTs(std::isfinite(x) ? x : 0.0, -25.0, 25.0); };
    v4Aero.clicks = {f(frontClicks), f(rearClicks)};
    retrimV4Wings();
}

void VehiclePhysics::setV4WingClickDeg(std::array<double, 2> clickDeg) {
    const auto f = [](double x) { return clampTs(std::isfinite(x) ? x : 0.0, 0.0, 5.0); };
    v4Aero.clickDeg = std::array<double, 2>{f(clickDeg[0]), f(clickDeg[1])};
    retrimV4Wings();
}

void VehiclePhysics::setV4AeroPackageDeg(std::array<double, 2> packageDeg) {
    const auto f = [](double x) { return clampTs(std::isfinite(x) ? x : 0.0, -90.0, 90.0); };
    v4Aero.packageDeg = {f(packageDeg[0]), f(packageDeg[1])};
    retrimV4Wings();
}

void VehiclePhysics::retrimV4Wings() {
    const auto trim = v4Aero.trimDeg();
    if (v4Aero.map && v4Aero.map->retrims(trim)) {
        auto copy = std::make_shared<AeroMap4D>(*v4Aero.map);
        copy->setTrimDeg(trim);
        v4Aero.map = std::move(copy);
    }
}

void VehiclePhysics::setChassisTorsionScale(double scale) {
    if (baseTorsionK <= 0.0) {
        return;
    }
    const double s = clampTs(std::isfinite(scale) ? scale : 1.0, 0.25, 2.5);
    torsionK = baseTorsionK * s;
    torsionC = baseTorsionC * std::sqrt(s);
}

void VehiclePhysics::setAeroWakeState(std::optional<AeroWakeState> wake, std::optional<double> towDragMult,
                                      double damageMult) {
    const double tow = towDragMult ? *towDragMult : wake ? wake->dragMultiplier : 1.0;
    aeroWake = wake.value_or(kCleanAirWakeState);
    wakeTowDragMult = std::isfinite(tow) ? tow : 1.0;
    damageDragMult = std::isfinite(damageMult) ? damageMult : 1.0;
}

double VehiclePhysics::towDragMultiplier() const {
    const double tow = wakeTowDragMult;
    return tow == 1.0 ? 1.0 : 1.0 - config.aero.towDragMult.value_or(1.0) * (1.0 - tow);
}

double VehiclePhysics::towBrakeLossMs2() const {
    const double m = towDragMultiplier();
    return m < 1.0 && m > 0.05 ? (aeroDragN * (1.0 - m)) / m / totalMassKg : 0.0;
}

void VehiclePhysics::setTrackEvolutionSample(const TrackEvolutionSample* sample) {
    const TrackEvolutionSample s = sample ? *sample : TrackEvolutionSample{};
    trackEvolution = s;
    const double scalarGrip = std::isfinite(s.gripMultiplier) ? s.gripMultiplier : 1.0;
    const double scalarMarble = std::isfinite(s.marbleLevel) ? s.marbleLevel : 0.0;
    constexpr std::array<std::pair<std::size_t, std::size_t>, 4> kSides{{{0, 1}, {1, 0}, {2, 3}, {3, 2}}};
    for (const auto& [i, j] : kSides) {
        wheelEvoGrip[i] = std::isfinite(s.wheelGripMultiplier[j]) ? s.wheelGripMultiplier[j] : scalarGrip;
        wheelMarbleLevel[i] = std::isfinite(s.wheelMarbleLevel[j]) ? s.wheelMarbleLevel[j] : scalarMarble;
    }
    trackTempC = std::isfinite(s.trackTempC) ? s.trackTempC : baseTrackTempC;
}

double VehiclePhysics::wheelWaterDepthMm(std::size_t i) const {
    const auto& w = wheelWaterMm;
    return w[0] > 0.0 || w[1] > 0.0 || w[2] > 0.0 || w[3] > 0.0 ? w[i] : waterMm;
}

double VehiclePhysics::wheelWetness(std::size_t i) const {
    const auto& w = wheelWaterMm;
    if (w[0] > 0.0 || w[1] > 0.0 || w[2] > 0.0 || w[3] > 0.0) {
        return w[i] > 0.0 ? wetnessFromWater(w[i]) : 0.0;
    }
    return waterMm > 0.0 ? wetnessFromWater(waterMm) : wetness;
}

double VehiclePhysics::takeFfbAverage() {
    const double mean = ffbSamples > 0 ? ffbSum / static_cast<double>(ffbSamples) : telemetry.ffbTorqueNorm;
    ffbSum = 0.0;
    ffbSamples = 0;
    return mean;
}

void VehiclePhysics::readKerbHits(std::array<double, 4>& hits, std::array<double, 2>& hz) const {
    hz = {};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& w = wheels[i];
        hits[i] = kerbHitLevel(w.kerbHit, staticCornerLoad(w.isFront));
        const std::size_t side = w.isLeft ? 0 : 1;
        hz[side] = js::max(hz[side], w.kerbHit.hitRateHz);
    }
}

std::size_t VehiclePhysics::takeFfbSubframeSamples(std::array<double, kFfbSubframeMax>& out) {
    if (ffbSubframeLen == 0) {
        out[0] = -telemetry.ffbTorqueNorm;
        return 1;
    }
    const std::size_t n = ffbSubframeLen;
    for (std::size_t k = 0; k < n; ++k) {
        out[k] = ffbSubframeSamples[k];
    }
    ffbSubframeLen = 0;
    return n;
}

void VehiclePhysics::setPerformanceMode(PerformanceModeName mode) {
    if (mode == performanceMode) {
        return;
    }
    performanceMode = mode;
    VehicleEvent e;
    e.kind = VehicleEvent::Kind::ChangedPerformanceMode;
    e.mode = mode;
    emit(e);
}

void VehiclePhysics::setElectricDriveMode(double index) {
    if (!config.electricDrive || !std::isfinite(index)) {
        return;
    }
    const auto& ed = *config.electricDrive;
    const auto i =
        static_cast<std::size_t>(clampTs(js::round(index), 0.0, static_cast<double>(ed.modes.size()) - 1.0));
    if (i == electricDriveMode) {
        return;
    }
    electricDriveMode = i;
    crankDeliveryFilter = {};
    axleDeliveryFilter = {};
}

void VehiclePhysics::resetLapEnergy(bool atLine) {
    if (ers2026 && atLine && lapFromLine) {
        lastLapBrakeHarvestJ = lapBrakeHarvestJ;
        lastLapBrakeKnown = true;
    }
    lapFromLine = atLine;
    lapDeployJ = 0.0;
    lapHarvestJ = 0.0;
    lapMguHHarvestJ = 0.0;
    lapDirectDeployJ = 0.0;
    lapBrakeHarvestJ = {};
}

void VehiclePhysics::armStandingStart() {
    if (ers2026) {
        ers2026->armStandingStart();
    }
}

bool VehiclePhysics::ersClipping() const {
    return ers2026 && ers2026->clipping();
}

bool VehiclePhysics::ersCanBoost() const {
    if (!ers2026) {
        return ersEnergyJ > 0.0;
    }
    if (ers2026->isStandingStart() || ersEnergyJ <= kCutEnergyMarginJ) {
        return false;
    }
    if (ersLowGrip) {
        return config.performanceModes.get(performanceMode).deployFraction > 0.0;
    }
    return true;
}

double VehiclePhysics::brakeBias() const {
    const auto& br = config.brakes;
    const double steps = config.performanceModes.get(performanceMode).ebbOffset + ebbUser;
    return clampTs(br.frontBias + br.ebbStep * steps, js::min(0.3, br.frontBias),
                   js::max(0.88, br.frontBias));
}

void VehiclePhysics::setBrakeBias(double val) {
    const auto& br = config.brakes;
    const double want = clampTs(val, js::min(0.3, br.frontBias), js::max(0.88, br.frontBias));
    ebbUser = (want - br.frontBias) / br.ebbStep - config.performanceModes.get(performanceMode).ebbOffset;
}

double VehiclePhysics::rpm() const {
    return engineOmega * kRads2Rpm;
}

void VehiclePhysics::applyRigidBodyCollision(double posDeltaX, double posDeltaZ, double velDeltaX,
                                             double velDeltaZ, double yawRateDeltaRadS) {
    for (const double v : {posDeltaX, posDeltaZ, velDeltaX, velDeltaZ, yawRateDeltaRadS}) {
        if (!std::isfinite(v)) {
            return;
        }
    }
    position.x += posDeltaX;
    position.z += posDeltaZ;
    velocity.x += velDeltaX;
    velocity.z += velDeltaZ;
    angularVelocity.y += yawRateDeltaRadS;
}

void VehiclePhysics::clearDynamicState() {
    v4 = V4TyreState{};
    v4Susp.dynamics = V4SuspensionDynamics{};
    v4Aero.clearDynamic();
    v4Drive.state = DrivelineV4State{};
    v4Drive.engineSpin = EngineSpin{};
    for (auto& w : wheels) {
        w.compression = 0.0;
        w.compressionVel = 0.0;
        w.suspensionForce = 0.0;
        w.deflection = 0.0;
        w.loadedRadius = 0.0;
        w.rollingRadius = 0.0;
        w.fz = 0.0;
        w.fx = 0.0;
        w.fy = 0.0;
        w.mz = 0.0;
        w.mzRack = 0.0;
        w.mzTwist = 0.0;
        w.mzTwistRack = 0.0;
        w.gyroSteerNm = 0.0;
        w.twistRad = 0.0;
        w.twistSteerRad = kNaN;
        w.patchHalfLengthM = 0.0;
        w.mx = 0.0;
        w.vx = 0.0;
        w.vy = 0.0;
        w.slipVelX = 0.0;
        w.slipAngleRad = 0.0;
        w.corneringStiffness = 0.0;
        w.combinedSlip = 0.0;
        w.slipOfPeak = 0.0;
        w.circleFraction = 0.0;
        w.camberLeftRad = 0.0;
        w.steerRad = 0.0;
        w.toeRad = 0.0;
        w.muX = 0.0;
        w.muY = 0.0;
        w.brakePressure = 0.0;
        w.brakeFrictionTorqueNm = 0.0;
        w.brakeTorqueNm = 0.0;
        w.driveTorqueNm = 0.0;
        if (!std::isfinite(w.rotationRad)) {
            w.rotationRad = 0.0;
        }
        if (!(std::isfinite(w.bandLoadShares[0]) && std::isfinite(w.bandLoadShares[1]) &&
              std::isfinite(w.bandLoadShares[2]))) {
            w.bandLoadShares = {1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0};
        }
        if (!std::isfinite(w.kerbHit.loadFastN + w.kerbHit.loadMeanN + w.kerbHit.hitPowN2 +
                           w.kerbHit.hitRateHz)) {
            w.kerbHit = KerbHitState{};
        }
    }
    clutchEngagement = 1.0;
    clutchSlipNorm = 0.0;
    stall.reset();
    icePlate = 0.0;
    iceArbPlate = 0.0;
    lsdLockTorque = 0.0;
    centreCouplingTorqueNm = 0.0;
    coupledLockTorqueNm = 0.0;
    eAxleTorqueNm = 0.0;
    eAxleCharge = 1.0;
    shaftTwistMeanRad = 0.0;
    shaftTwistHalfDiffRad = 0.0;
    chassisTwistRad = 0.0;
    chassisTwistVelRadS = 0.0;
    stepIcePowerSumW = 0.0;
    stepShaftPowerSumW = 0.0;
    stepPowerSamples = 0;
    if (!std::isfinite(coolantTempC)) {
        coolantTempC = 90.0;
    }
    hubPrevAngVelSet = false;
    rollTorqueFront = 0.0;
    rollTorqueRear = 0.0;
    mgukTorque = 0.0;
    powerCapOmegaStep = 0.0;
    lastIceDriveNm = 0.0;
    lastMotorDriveNm = 0.0;
    aeroFrontN = 0.0;
    aeroDownN = 0.0;
    aeroDragN = 0.0;
    rideFront = 0.0;
    rideRear = 0.0;
    bodySpecificForce = Vec3{};
    turboBoost = 0.0;
    std::fill(extraTurboBoosts.begin(), extraTurboBoosts.end(), 0.0);
    ffbSum = 0.0;
    ffbSamples = 0;
    ffbSubframeSamples = {};
    telemetry.ffbTorqueNorm = 0.0;
    if (!std::isfinite(ersEnergyJ)) {
        ersEnergyJ = config.ers.ersMaxCharge;
    }
    if (!std::isfinite(fuelKg)) {
        setFuelMass(totalMassKg - config.chassis.totalMassKg);
    }
}

bool VehiclePhysics::tyreStateSane() const {
    const auto tyreC = [](double c) { return c > -100.0 && c < 1500.0; };
    const auto discC = [](double c) { return c > -100.0 && c < 2500.0; };
    for (const auto& w : wheels) {
        bool ok = tyreC(w.surfaceTempC) && tyreC(w.flashTempC) && tyreC(w.coreTempC);
        for (std::size_t k = 0; k < 3; ++k) {
            ok = ok && tyreC(w.bandTempsC[k]) && tyreC(w.bandFlashC[k]) && tyreC(w.bandCarcassTempsC[k]) &&
                 tyreC(w.bandCoreTempsC[k]) && std::isfinite(w.bandWear[k]) &&
                 std::isfinite(w.bandHeatHistoryKs[k]);
        }
        for (std::size_t k = 0; k < 16; ++k) {
            ok = ok && tyreC(static_cast<double>(w.circumferentialTempsC[k])) &&
                 std::isfinite(w.circumferentialWear[k]);
        }
        ok = ok && std::isfinite(w.wear) && std::isfinite(w.flatSpotSeverity) &&
             std::isfinite(w.grainLevel) && std::isfinite(w.blisterLevel) && std::isfinite(w.dirtyLevel) &&
             w.pressurePsi > 0.0 && w.pressurePsi < 200.0 && tyreC(w.rimTempC) && tyreC(w.gasTempC) &&
             std::isfinite(w.brakeDisc.discThicknessMm) && discC(w.brakeDisc.surfaceTempC) &&
             discC(w.brakeDisc.coreTempC) && std::isfinite(w.brakeDisc.muFactor);
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool VehiclePhysics::stateIsSane() const {
    const Vec3& p = position;
    const Vec3& v = velocity;
    const Vec3& w = angularVelocity;
    const Quat& q = quaternion;
    const double sum = p.x + p.y + p.z + v.x + v.y + v.z + w.x + w.y + w.z + q.x + q.y + q.z + q.w +
                       engineOmega + chassisTwistRad;
    if (!std::isfinite(sum + fuelKg + ersEnergyJ)) {
        return false;
    }
    if (v.lengthSq() > kBlownUpSpeedMs * kBlownUpSpeedMs ||
        w.lengthSq() > kBlownUpSpinRads * kBlownUpSpinRads) {
        return false;
    }
    for (const auto& wh : wheels) {
        if (!std::isfinite(wh.omega + wh.hubY + wh.hubVy + wh.slipRatio + wh.tanSlipAngle + wh.complianceRad +
                           wh.camberComplianceRad + wh.rearToeComplianceRad + wh.twistRad)) {
            return false;
        }
    }
    return true;
}

void VehiclePhysics::updateBasis() {
    const auto b = quaternion.basis();
    ex = b[0];
    ey = b[1];
    ez = b[2];
}

void VehiclePhysics::addForceAt(const Vec3& f, const Vec3& point) {
    force.add(f);
    Vec3 r;
    r.subVectors(point, position);
    Vec3 t;
    t.crossVectors(r, f);
    torque.add(t);
}

void VehiclePhysics::addDragAtCentre(const Vec3& air, double perMs, std::optional<double> centreY) {
    const double cy = centreY ? *centreY : config.aero.dragCentreY.value_or(0.0);
    Vec3 f = air;
    f.multiplyScalar(-perMs);
    Vec3 p = Vec3{0.0, cy, 0.0}.rotated(quaternion);
    p.add(position);
    addForceAt(f, p);
}

double VehiclePhysics::wheelGyroSteerNm(const WheelState& w, const Vec3& fw) const {
    const auto& axle = axles[w.isFront ? 0 : 1];
    const double camberRate =
        (w.isLeft ? 1.0 : -1.0) * axle.spec.camberGainKinematic * kDeg2Rad * w.compressionVel;
    const double p = angularVelocity.dot(fw) - camberRate;
    return -axle.wheelInertia * w.omega * p;
}

double VehiclePhysics::axleTwistRad(bool front) const {
    return (front ? 1.0 - torsionFrontShare : -torsionFrontShare) * chassisTwistRad;
}

void VehiclePhysics::addHubInertiaMoments(double h, bool twisting) {
    const double cgY = config.chassis.cgHeight + rideHeightOffsetM;
    const Vec3 bsf = bodySpecificForce;
    Vec3 hubAcc = bsf;
    hubAcc.addScaledVector(ey, -bsf.dot(ey));
    Vec3 hubS;
    Vec3 r;
    Vec3 tmp;
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& w = wheels[i];
        const std::size_t ai = w.isFront ? 0 : 1;
        const double radius = tyreRadiusOf(w);
        const double m = axles[ai].unsprungMass;
        r.set(w.hardpoint.x, radius - cgY, w.hardpoint.z).applyQuaternion(quaternion);
        hubS.addScaledVector(r, m);
        tmp.crossVectors(hubAcc, r).multiplyScalar(m);
        torque.add(tmp);
        if (!twisting) {
            continue;
        }
        if (w.isFront) {
            rollTorqueFront += tmp.dot(ez);
        } else {
            rollTorqueRear += tmp.dot(ez);
        }
    }
    const Vec3 w = angularVelocity;
    if (hubPrevAngVelSet) {
        Vec3 alpha;
        alpha.subVectors(w, hubPrevAngVel).divideScalar(h);
        force.sub(tmp.crossVectors(alpha, hubS));
    }
    r.crossVectors(w, hubS);
    force.sub(tmp.crossVectors(w, r));
    hubPrevAngVel = w;
    hubPrevAngVelSet = true;
}

void VehiclePhysics::addMassMomentsV4(double h, bool twisting) {
    const Quat q = quaternion;
    const auto inWorld = [&q](const std::array<double, 2>& s) { return Vec3{0.0, s[0], s[1]}.rotated(q); };
    const Vec3 up0 = ey;
    const Vec3 sprung = inWorld(v4Mass.sprung);
    const std::array<Vec3, 2> hubs{inWorld(v4Mass.hubs[0]), inWorld(v4Mass.hubs[1])};
    Vec3 all = sprung;
    all.add(hubs[0]).add(hubs[1]);
    Vec3 along = bodySpecificForce;
    if (pinnedForSettle) {
        along.x = 0.0;
        along.z = 0.0;
    }
    const double upN = along.dot(up0);
    along.addScaledVector(up0, -upN);
    Vec3 up = up0;
    up.multiplyScalar(upN);
    Vec3 t;
    t.crossVectors(along, all);
    torque.add(t);
    t.crossVectors(up, sprung);
    torque.add(t);
    if (twisting) {
        rollTorqueFront += t.crossVectors(along, hubs[0]).dot(ez);
        rollTorqueRear += t.crossVectors(along, hubs[1]).dot(ez);
    }
    const Vec3 w = angularVelocity;
    if (hubPrevAngVelSet) {
        Vec3 alpha;
        alpha.subVectors(w, hubPrevAngVel).divideScalar(h);
        const auto drag = [&alpha, &w](const Vec3& s) {
            Vec3 f;
            Vec3 spin;
            Vec3 r;
            f.crossVectors(alpha, s);
            r.crossVectors(w, s);
            f.add(spin.crossVectors(w, r));
            return f;
        };
        const Vec3 flat = drag(all);
        const Vec3 lift = drag(sprung);
        force.sub(flat);
        force.addScaledVector(up0, flat.dot(up0) - lift.dot(up0));
    }
    hubPrevAngVel = w;
    hubPrevAngVelSet = true;
}

double VehiclePhysics::rollMomentOf(const Vec3& f, const Vec3& point) const {
    const double rx = point.x - position.x;
    const double ry = point.y - position.y;
    const double rz = point.z - position.z;
    return ez.x * (ry * f.z - rz * f.y) + ez.y * (rz * f.x - rx * f.z) + ez.z * (rx * f.y - ry * f.x);
}

void VehiclePhysics::stepChassisTwist(double h) {
    const double af = torsionFrontShare;
    const double ar = 1.0 - af;
    const double tau = ar * rollTorqueFront - af * rollTorqueRear;
    rollTorqueFront = 0.0;
    rollTorqueRear = 0.0;
    const double invI = 1.0 / js::max(1e-6, af * ar * inertiaBody.z);
    const double k = torsionK;
    const double c = torsionC;
    chassisTwistVelRadS = (chassisTwistVelRadS + h * invI * (tau - k * chassisTwistRad)) /
                          (1.0 + h * c * invI + h * h * k * invI);
    const double next = chassisTwistRad + h * chassisTwistVelRadS;
    if (std::abs(next) > torsionMaxRad) {
        chassisTwistRad = js::sign(next) * torsionMaxRad;
        chassisTwistVelRadS = 0.0;
    } else {
        chassisTwistRad = next;
    }
}

Vec3 VehiclePhysics::applyInverseInertia(const Vec3& v) const {
    const Quat qi = quaternion.inverted();
    Vec3 out = v.rotated(qi);
    out.set(out.x / inertiaBody.x, out.y / inertiaBody.y, out.z / inertiaBody.z);
    return out.rotated(quaternion);
}

double VehiclePhysics::inverseMassAlong(const Vec3& r, const Vec3& d) const {
    Vec3 rxd;
    rxd.crossVectors(r, d);
    const Vec3 w2 = applyInverseInertia(rxd);
    rxd.crossVectors(w2, r);
    return 1.0 / totalMassKg + d.dot(rxd);
}

void VehiclePhysics::applyImpulseAt(const Vec3& j, const Vec3& r) {
    velocity.addScaledVector(j, 1.0 / totalMassKg);
    Vec3 rxd;
    rxd.crossVectors(r, j);
    const Vec3 w2 = applyInverseInertia(rxd);
    angularVelocity.add(w2);
}

} // namespace lcd::v4
