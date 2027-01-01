/**
 * What the web version makes of car files, for `tests/car_test.cpp` to compare `content/car_file.cpp` with: the game's
 * own cars, the Bonneville, two that change nearly everything, and hundreds made up with mistakes in them. From the
 * repository's root:
 *
 *   npx tsx native/tools/car-reference.ts > native/tests/car_reference.json
 */
import { readFileSync } from "node:fs";
import path from "node:path";
import { modSimProfile } from "../../src/lib/mods/mod-physics";
import { defaultDiscThicknessMm } from "../../src/lib/sim/brake-physics";
import { suspensionSupportsHeave, type AxleSuspensionData, type CarPhysicsConfig, type DamperControllerData, type DamperSettingsUnits } from "../../src/lib/sim/f12026-car/F12026CarConfig";
import type { AidDials, CarSimProfile } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { resolveAxleCompliance } from "../../src/lib/sim/f12026-car/suspension-compliance";
import { BUMP_RUBBER_DEFAULTS, createTyreRuntime } from "../../src/lib/sim/f12026-car/VehiclePhysics";
import type { LutPoints } from "../../src/lib/sim/lut";
import { AMG_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/AmgGt3Sim";
import { LC_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/LcGt3Sim";
import { LC25_SIM_PROFILE } from "../../src/lib/sim/f12025-car/Lc25Sim";
import { LC26_SIM_PROFILE } from "../../src/lib/sim/f12026-car/Lc26Sim";
import { LC_LMDH_SIM_PROFILE } from "../../src/lib/sim/proto/LcLmdhSim";
import { NISSAN_R32_SIM_PROFILE as SKYLINE_4 } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE as SKYLINE } from "../../src/lib/sim/classic/NissanR33Sim";
import { VW_SCIROCCO_SIM_PROFILE as SCIROCCO } from "../../src/lib/sim/road/VwSciroccoSim";
import { buildDoubleWishboneHardpoints } from "../../src/lib/sim/suspension-kinematics";

type Plan = [number, number][];
type Value = number | boolean | undefined;

// ---- A car's values, in the order of `valuesOf` in tests/car_test.cpp

function valuesOf(profile: CarSimProfile, plan: Plan | undefined): [string, number][] {
  const out: [string, number][] = [];
  const add = (name: string, ...values: Value[]) => {
    values.forEach((v, i) => out.push([values.length > 1 ? `${name}.${i}` : name, v === undefined ? NaN : Number(v)]));
  };
  const curve = (name: string, points: LutPoints | undefined) => {
    add(`${name}.size`, points?.length ?? -1);
    points?.forEach(([x, y], i) => add(`${name}[${i}]`, x, y));
  };
  const c: CarPhysicsConfig = profile.config;

  const ch = c.chassis;
  add("frontWheelDrive", c.drivenAxle === "front");
  add("mass", ch.totalMassKg, ch.frontWeightFraction, ch.wheelbase, ch.cgHeight);
  add("inertia", ch.inertia.pitch, ch.inertia.roll, ch.inertia.yaw);
  add("fuelTank", ch.fuelTank?.y ?? 0, ch.fuelTank?.z ?? 0);
  curve("plan", (plan ?? ch.bodyPlan ?? []) as LutPoints);
  const twist = ch.chassisTorsion;
  add("twist", twist?.torsionalStiffnessNmPerDeg, twist?.torsionalDampingNmsPerDeg, twist && (twist.frontRollInertiaShare ?? 0.46), twist && (twist.maxTwistDeg ?? 2.5));
  add("steering", ch.maxRoadWheelDeg, profile.steerRatio ?? 12.6, ch.steerComplianceDegPerKN ?? 0, ch.ffbMechanicalTrailM ?? 0.012, ch.ffbReferenceNm ?? 600);
  const help = ch.powerSteering;
  add("powerSteering", help?.steeringRatio, help?.deadbandNm, help?.rampNm, help?.maxRatio, help?.speedFadeMs?.[0], help?.speedFadeMs?.[1]);

  const geometry = c.suspensions.front.actuation === "pull_rod" ? "f1" : "gt3";
  const damper = (name: string, d: DamperSettingsUnits, knee: number, rebound: number) =>
    add(name, d.slow_bump, d.fast_bump, d.slow_rebound, d.fast_rebound, knee, rebound);
  const axle = (name: string, s: AxleSuspensionData, d: DamperControllerData, front: boolean) => {
    add(`${name}.track`, front ? ch.trackWidthFront : ch.trackWidthRear);
    add(`${name}.hub`, front ? ch.unsprungMassFront : ch.unsprungMassRear, front ? ch.wheelInertiaFront : ch.wheelInertiaRear, s.staticCamber, s.camberGainKinematic);
    const links = buildDoubleWishboneHardpoints(s.hardpoints, front, s.actuation, { geometry, rockerProgressivityPerM: s.rockerProgressivityPerM, isStrut: s.type === "SuspensionType_Strut" });
    for (const key of ["carTopFront", "carTopRear", "carBottomFront", "carBottomRear", "tyreTop", "tyreBottom", "carSteer", "tyreSteer"] as const) add(`${name}.${key}`, ...links[key]);
    add(`${name}.links`, links.isStrut, links.rockerProgressivityPerM);
    const flex = resolveAxleCompliance(s, front);
    add(`${name}.flex`, flex.camberRadPerN, flex.latToeRadPerN, flex.longToeRadPerN);
    add(`${name}.springs`, s.springs.wheel_rate, s.springs.helper_rate, s.springs.helper_range, s.droopTravel, s.arb);
    const b = s.bumpStop;
    add(`${name}.bumpStop`, b.range, b.rate, b.progression, b.packerGap ?? 0, b.damper ?? BUMP_RUBBER_DEFAULTS.damper, b.risingDamper ?? BUMP_RUBBER_DEFAULTS.risingDamper,
      b.reboundElasticShare ?? BUMP_RUBBER_DEFAULTS.reboundElasticShare, b.reboundDamperShare ?? BUMP_RUBBER_DEFAULTS.reboundDamperShare, b.hardStop?.range, b.hardStop?.rate);
    // As the suspension step of VehiclePhysics does it
    const knee = d.fastThresholdMs;
    const rebound = d.fastReboundThresholdMs ?? knee;
    damper(`${name}.damper`, d.base, knee, rebound);
    damper(`${name}.rollDamper`, d.roll, knee, knee);
    damper(`${name}.pitchDamper`, d.pitch, knee, knee);
    const heaves = suspensionSupportsHeave(s.type);
    add(`${name}.heaves`, heaves);
    if (!heaves) return;
    add(`${name}.heave`, s.heave.rate, s.heave.progressiveRate ?? 0, s.heave.gap, s.heave.packerGap, s.heave.packerRate);
    damper(`${name}.heaveDamper`, d.heave, d.heaveFastThresholdMs ?? knee, d.heaveFastReboundThresholdMs ?? d.heaveFastThresholdMs ?? rebound);
  };
  axle("front", c.suspensions.front, c.suspensions.dampers_controller.front, true);
  axle("rear", c.suspensions.rear, c.suspensions.dampers_controller.rear, false);

  const e = c.engine;
  curve("power", e.powerCurve);
  curve("overrun", e.coastCurve);
  curve("throttle", e.throttleResponseCurve);
  curve("torqueForGear", e.torqueByGear);
  add("engine", e.idleRpm, e.inertia, e.limiterCutS, e.airDensitySensitivity ?? 0);

  const g = c.gearbox;
  add("ratios.size", g.ratios.length);
  g.ratios.forEach((r, i) => add(`ratios[${i}]`, r));
  add("gearbox", g.reverse, g.finalDrive, g.efficiency, g.shiftTimeS, g.downshiftTimeS ?? g.shiftTimeS, g.shiftTorqueFraction, g.upshiftCutS, g.upshiftNeutralS, g.upshiftCutLift ?? false);
  const down = g.downshift;
  add("down", down?.neutralS, down?.clutchReleaseS, down?.clutchHomeS, down?.blip?.level, down?.blip?.riseS, down && (down.overRevRpm ?? -200));
  add("gears", g.gears.redline_rpm, g.gears.upshift_rpm, g.gears.downshift_rpm, g.gears.brake_downshift_rpm, g.gears.spin_upshift ?? false);
  add("clutch", c.clutch.maxTorqueNm, c.clutch.biteRpm, c.clutch.lockRpm, c.clutch.launchRpm, c.clutch.antiStall ?? false);
  const d = c.differential.settings;
  add("differential", d.power, d.coast, d.preload, d.friction_faces, d.power_ramp_deg, d.coast_ramp_deg, c.differential.halfshaft?.stiffnessNmPerRad, c.differential.halfshaft?.dampingNmsPerRad);
  const lock = c.differential.brakeLock;
  add("lock", ...[lock?.power, lock?.coast].flatMap((map) => [map?.torqueNm, map?.deadZone, map?.fullSpin]));
  const second = c.awd?.secondaryDiff;
  add("awd", c.awd?.centre.rampNmPerRadS, c.awd?.centre.maxTorqueNm, second?.power, second?.coast, second?.preload, second?.friction_faces, second?.power_ramp_deg, second?.coast_ramp_deg);
  curve("awd.byGear", c.awd?.centre.maxTorqueByGear);
  add("awd.overrun", c.awd && (c.awd.centre.overrunTorqueNm ?? 0));

  const b = c.brakes;
  const material = b.discMaterial ?? "carbon-ceramic";
  const migration = b.migration ?? { amount: 0.015, rampStart: 0 };
  add("brakes", b.maxTorqueNm, b.front_bias, b.ebbStep, b.brakeByWire ?? true, b.handbrakeTorqueNm ?? 0, b.discStartTempC ?? 380, b.garageDiscTempC, b.ductShare ?? 1, b.rearDuctShare ?? 1);
  add("discs", ["carbon-ceramic", "endurance-carbon", "endurance-steel"].indexOf(material), b.discThicknessMm?.front ?? defaultDiscThicknessMm(material, true), b.discThicknessMm?.rear ?? defaultDiscThicknessMm(material, false));
  add("migration", migration.amount, migration.rampStart, migration.exponent ?? 1);
  curve("pads", b.padMuCurve ?? []);

  const a = c.aero;
  add("aero", a.front_lift, a.rear_lift, a.drag, a.dragCentreY, a.front_target_height, a.rear_target_height, a.floorOffsetY, a.towDragMult ?? 1, a.airDensity, a.sideForceSlopeArea, a.sideForcePosZ);
  add("wings", a.wings.length);
  a.wings.forEach((w, i) => {
    add(`wings[${i}]`, ["FRONT_WING", "VENTURI_FLOOR", "REAR_WING"].indexOf(w.name), ["front", "rear", "mean"].indexOf(w.heightRef), w.area, w.positionZ, w.angleDeg);
    curve(`wings[${i}].lift`, w.lutAOA_CL);
    curve(`wings[${i}].drag`, w.lutAOA_CD);
    curve(`wings[${i}].liftForHeight`, w.lutGH_CL_mult);
    curve(`wings[${i}].dragForHeight`, w.lutGH_CD_mult);
  });

  const names = Object.keys(c.tyreCompounds);
  add("compounds", names.length);
  add("slots", ...(["soft", "medium", "hard", "intermediate", "wet"] as const).map((s) => names.indexOf(c.compoundSlots[s])));
  for (const compound of Object.values(c.tyreCompounds)) {
    for (const rear of [false, true]) {
      const t = createTyreRuntime(compound!, rear);
      const name = rear ? "rearTyre" : "frontTyre";
      const { modelData: m, thermalData: h, pressureData: p, camberData: k, wetTraits: w, wear } = t.data;
      const size = rear ? t.data.rear : t.data.front;
      add(`${name}.size`, size.width, size.radius, size.rimRadius, size.verticalRateScale, size.radiusGrowthPerRadS);
      add(`${name}.friction`, m.curve === "brush", m.Dy0, m.Dx0, m.lsExpY, m.lsExpX, t.fz0, m.brakeDxMod ?? 0);
      curve(`${name}.frictionCurveY`, m.dyCurve);
      curve(`${name}.frictionCurveX`, m.dxCurve);
      add(`${name}.peak`, m.friction_limit_angle && m.friction_limit_angle > 0 ? m.friction_limit_angle : 7.5, m.slip_ratio_limit, m.pKy2, m.falloff_level, m.use_slip_falloff, m.falloff_slope);
      add(`${name}.crossed`, m.new_combined, m.fx_shift_SA, m.fx_scale_SA, m.fy_shift_SR, m.fy_scale_SR);
      add(`${name}.brush`, m.curveFullness ?? 0, m.peakSlipLoadGain ?? 0, m.peakSlipLoadRefN, m.peakSlipPressureGain ?? 0, m.combinedExponent ?? 2, m.longStiffnessMult, m.speedSensitivity ?? 0);
      add(`${name}.relaxation`, m.relaxationLengthX, m.relaxationLengthY);
      add(`${name}.rolling`, m.rollingResistance, m.rollingResistanceSpeedSq ?? 0, m.rollingResistanceSlipGain ?? 0, m.rollingResistanceSlipMax, m.verticalDamping, m.trailShare);
      curve(`${name}.heat.grip`, h.thermalPerformanceCurve);
      add(`${name}.heat`, ...h.optimalTempC, h.surfaceHeatCapacity, h.coreHeatCapacity, h.surfaceToCore, h.subsurfaceHeatCapacity, h.surfaceToSubsurfaceTransfer, h.subsurfaceToCoreTransfer);
      add(`${name}.sliding`, h.slipHeatShare, h.frictionHeatToSubsurface ?? 0.22, h.slipHeatAtPeak ?? false, h.hysteresis, h.rollingHeatToSubsurface ?? 0.6, h.surfaceHysteresis ?? 0);
      add(`${name}.cooling`, h.surfaceCooling[0], h.surfaceCooling[1], h.surfaceCooling[2] ?? 0, ...h.coreCooling, h.roadConductance);
      const r = t.rimGas;
      add(`${name}.rim`, r.rimHeatCapacityJK, r.gasHeatCapacityJK, r.rimBrakeOverlapAreaM2, r.discToRimEmissivity, ...r.discToRimConvectionWK, ...r.rimToAmbientConvectionWK,
        r.rimToGasConductanceWK, r.carcassToGasConductanceWK, r.carcassVolumeStretchPerPsi);
      add(`${name}.warm`, h.thermalVerticalK, h.thermalVerticalRefC, h.stripCamberShift, h.pressureHeat?.slipGain ?? 0, h.pressureHeat?.crownGain ?? 0, h.dryOverheatSensitivity, t.heatHistoryLoss);
      add(`${name}.tread`, h.tread?.grainGain, h.tread?.grainGamma, h.tread?.blisterGain, h.tread?.blisterGamma, h.tread && (h.tread.wearOffWithSlip ?? false));
      add(`${name}.pressure`, p.optimalPsi, p.setPsi, p.coldRefC, p.blanketC, p.pressureRollingGain ?? 0, p.pressureGripSensitivity, p.pressureGripLossPerPsi);
      curve(`${name}.springRate`, p.pressureSpringCurve);
      add(`${name}.camber`, k.camberGain, k.contact_camber_c1, k.contact_camber_c2, k.dcamber0, k.dcamber1, k.dcamber0_x, k.dcamber1_x);
      curve(`${name}.camberCurve`, k.dcamberLut);
      add(`${name}.wet`, w?.dryGrip, w?.wetGrip, w?.clearMm, w && (w.treadDepthMm ?? 0), w?.tempShiftC, w?.dryWearScale, w?.dryHeatScale, w?.wetWearScale);
      curve(`${name}.wear`, wear?.curve);
      add(`${name}.wearLoad`, wear && (wear.loadScaled ?? false), wear?.loadRefN, t.data.flatSpotSoftness ?? 1);
    }
  }

  const x = profile.electronics!;
  add("fuel", profile.fuelLPerS1000Rpm, profile.fuelFlowKgS ?? 0.0278);
  add("abs", ...x.absLevels);
  add("traction", ...x.tcLevels);
  const tight = x.tcLateralTightening ?? { gain: 0.14, exponent: 1.3, floor: 0.42 };
  add("electronics", x.absRateHz, x.tcRateHz, tight.gain, tight.exponent, tight.floor, x.tcStyle === "road");
  const dials = (name: string, l: AidDials) => add(name, l.tcLevel, l.tc2Level, l.absLevel);
  dials("pro", profile.assistDials.pro);
  dials("semiPro", profile.assistDials.semi_pro);
  dials("assisted", profile.assistDials.assisted);

  const ap = { tc: x.autopilotTcLevels ? profile.autopilotTc : undefined, abs: profile.autopilotAbs };
  for (const preset of ["semi_pro", "assisted"] as const) {
    const own = profile.assistDials[preset];
    add(`autopilot.${preset}`, ap.tc?.[preset] ?? own.tcLevel, own.tc2Level, ap.abs?.[preset] ?? own.absLevel);
  }
  add("autopilot.slips", ...(ap.tc ? x.autopilotTcLevels! : []));
  add("autopilot", profile.braking.lowG, profile.braking.aeroG, profile.braking.refMs, profile.understeerRadPerMs2, ["f1", "gt3", "road"].indexOf(profile.racingLine ?? "f1"));
  const model = profile.speedProfile;
  add("planning", model?.massKg, model?.downforceCoef, model?.dragCoef, model?.rearDownforceShare, model?.rearWeightFraction, model?.muLat, model?.muLong,
    model?.maxBrakeForceN, model?.maxDrivePowerW, model?.vMaxMs, model && (model.muLoadExp ?? 0));

  add("response", e.torqueResponseS?.rise, e.torqueResponseS?.fall);
  const turbo = profile.turbo ? e.turbo : undefined;
  const more = (turbo && e.extraTurbos) ?? [];
  add("turbos", more.length);
  for (const t of [turbo, ...more]) add("turbo", t?.maxBoost, t?.referenceRpm, t?.gamma, t?.spoolUpS, t?.spoolRefRpm, t?.spoolDownS, t?.displayMaxBoostBar, t && (t.throttleInBoostLaw ?? false));
  add("antiLag", turbo?.antiLag?.boost, turbo?.antiLag?.belowPlate, turbo?.antiLag?.minRpm);
  a.wings.forEach((w, i) => {
    curve(`wings[${i}].liftForYaw`, w.lutYaw_CL_mult);
    curve(`wings[${i}].dragForYaw`, w.lutYaw_CD_mult);
  });
  add("plank", a.plank?.y, a.plank?.frontZ, a.plank?.rearZ);
  const map = a.rhMap;
  add("map", map?.clA, map?.cdA, map?.frontPickupY, map?.rearPickupY, map?.frontDelayS, map?.rearDelayS, map?.dragDelayS);
  if (map) {
    add("map.rearHeights", ...map.rearRh);
    add("map.frontHeights", ...map.frontRh);
    for (const [name, table] of [["lift", map.cl], ["drag", map.cd], ["balance", map.balance]] as const) table.forEach((row, i) => add(`map.${name}[${i}]`, ...row));
    for (const lean of ["roll", "yaw"] as const) for (const [name, key] of [["lift", "Cl"], ["drag", "Cd"], ["balance", "Balance"]] as const) curve(`map.${lean}.${name}`, map[`${lean}${key}`]);
  }
  add("drySlide", x.tcDryRearSlide?.gain, x.tcDryRearSlide?.from);
  add("ramAir", e.ramAirGainPerKPa ?? 0);
  curve("powerCap", e.outputPowerCap?.curve);
  add("gearSets", c.gearSets?.length ?? 0);
  for (const set of c.gearSets ?? []) add("gearSet", set.reverse, set.finalDrive, ...set.ratios);
  add("sensitivity", a.wakeSensitivity?.damageDragMult, a.wakeSensitivity?.frontLiftWakeMult, a.wakeSensitivity?.diffuserDraftLiftMult);
  const cool = a.cooling;
  add("cooling", cool?.brakeDuctFrontCdAPerStep, cool?.brakeDuctFrontClAPerStep, cool?.brakeDuctRearCdAPerStep, cool?.brakeDuctRearClAPerStep, cool?.radiatorCdAPerStep, cool?.radiatorClAPerStep);
  add("aids", profile.tcSlipAngleDial ?? false, profile.enduranceAbsMaps ?? false, x.tc1PeakShare, ...(["pro", "semi_pro", "assisted"] as const).map((p) => profile.assistDials[p].tcSlipAngleLevel));
  curve("powerCapForSpeed", e.outputPowerCap?.vsSpeedKmh);
  const hybrid = profile.hasErs ? c.ers : undefined;
  const dial = profile.hasErs ? c.hybridDials : undefined;
  curve("hybrid.drive", hybrid?.torqueLut);
  curve("hybrid.charge", hybrid?.coastLut);
  curve("hybrid.forGear", hybrid && (hybrid.deployVsGear ?? [[0, 1], [1, 1]]));
  add("hybrid", hybrid?.ERS_MAX_DEPLOY, hybrid?.maxHarvestW, hybrid?.ERS_MAX_CHARGE, hybrid?.deployEfficiency, hybrid?.harvestEfficiency, hybrid?.mguDemandFilter?.maxHz, hybrid?.mguDemandFilter?.belowKmh,
    hybrid?.pitLaneElectric?.cruiseKmh, hybrid?.pitLaneElectric?.cruiseS, hybrid?.pitLaneElectric?.maxKmh, hybrid?.pitLaneElectric?.minSoc, hybrid && (profile.motorOnGearbox ?? false));
  add("hybrid.dials", dial?.deployStepsKw[dial.defaultDeployIndex], dial?.regenStepsKw[dial.defaultRegenIndex], dial?.minDeploySpeedKmh, dial && (dial.socTarget ?? 0.5), ...(dial?.deployStepsKw ?? []), ...(dial?.regenStepsKw ?? []));
  const blocks = a.plankPhysics;
  add("skidBlocks", blocks?.kLinearNm, blocks?.kExpNm, blocks?.betaPerM, blocks?.dampNsPerM, blocks?.frictionMu, blocks?.initialWearMarginMm, blocks?.wearMmPerMJ);
  add("steered", x.tcSteerTightening?.fullAtRimDeg, x.tcSteerTightening?.floor);
  add("usualToe", profile.staticToeDeg?.front ?? 0, profile.staticToeDeg?.rear ?? 0);
  const byWork = profile.fuelLPerS1000Rpm === undefined && profile.fuelFlowKgS === undefined ? profile.fuelFromEngineWork : undefined;
  add("fuelByWork", byWork?.brakeThermalEfficiency, byWork?.lowerHeatingValueMJPerKg, byWork?.idleKgS);
  add("wings.dragHeight", ...a.wings.map((w) => w.dragY));
  const rules = hybrid && !dial ? hybrid : undefined;
  add("formula", rules?.deployPerLapJ, rules?.harvestPerLapJ, rules && (rules.standingStartLockoutKmh ?? 0), rules?.liftThrottle, rules?.topGearLiftHarvestW, rules?.liftHarvestEveryGear?.maxAxleTorqueNm,
    rules?.mguH?.maxHarvestW, rules?.mguH?.motorMaxW, rules?.mguH?.spoolUpS, rules?.mguH?.liftFloorBoostFraction);
  curve("formula.onTurbo", rules?.mguH?.harvestCurve);
  for (const mode of ["PSH", "RAC", "BAL", "LIC", "CHR"] as const) {
    const m = rules && c.performanceModes[mode];
    add(`formula.${mode}`, m?.deployFraction, m?.socFloor, m?.brakeHarvestScale, m?.liftHarvestScale, m?.topGearClipHarvestW, m?.partThrottleHarvestW, m?.coastTorqueScale, m?.ebbOffset);
    curve(`formula.${mode}.forSpeed`, m?.deployVsSpeed);
    curve(`formula.${mode}.driveAbove`, m?.energyManagement?.deployAboveSPerMJ);
    curve(`formula.${mode}.chargeBelow`, m?.energyManagement?.superclipBelowSPerMJ);
  }
  add("flaps", ...(profile.hasDrs ? [a.drsTransitionS, a.drsCloseThrottle] : [undefined, undefined]), map?.activeAero.dClAFront, map?.activeAero.dClARear, map?.activeAero.dCdA);
  a.wings.forEach((w, i) => add(`wings[${i}].open`, w.drs?.clMult, w.drs?.cdMult));
  const three = c.differential;
  add("differential.dials", three.diffEntryLevel ?? 4, three.diffMidLevel ?? 5, three.diffExitLevel ?? 6, three.threePhase ? (three.hiSpdSwitchKmh ?? 250) : undefined, three.coastBraking, profile.cockpitDiff ?? false);
  add("rules", rules && rules.regulations === "f1-2026", profile.hasDrs ? profile.defaultOvertakingRules !== "drs-rear" : undefined, a.liftNormalToAir ?? false);
  curve("fuelFlowForSpeed", profile.fuelFlowCurveKgS);
  add("softInWet", e.wetPedalMap ?? false);
  for (const name of ["low_downforce", "balanced", "high_downforce"] as const) add(`package.${name}`, ...profile.aeroPackagesDeg[name]);
  return out;
}

// ---- Fingerprints: as in tools/fingerprint.ts and tests/fingerprint.hpp

class Hash {
  private a = 0x811c9dc5;
  private b = 0x1234567;
  private readonly view = new DataView(new ArrayBuffer(8));
  add(value: number): void {
    this.view.setFloat64(0, value);
    if (Number.isNaN(value)) this.view.setUint32(0, 0x7ff80000), this.view.setUint32(4, 0);
    for (const word of [this.view.getUint32(0), this.view.getUint32(4)]) {
      this.a = Math.imul(this.a ^ word, 0x01000193);
      this.a ^= this.a >>> 15;
      this.b = Math.imul(this.b ^ word, 0x5bd1e995);
      this.b ^= this.b >>> 13;
    }
  }
  text(value: string): void {
    const bytes = Buffer.from(value);
    this.add(bytes.length);
    bytes.forEach((byte) => this.add(byte));
  }
  result(): [number, number] {
    return [this.a >>> 0, this.b >>> 0];
  }
}

/** Everything in it, with the names and their order */
function addJson(hash: Hash, v: unknown): void {
  if (typeof v === "number") hash.add(1), hash.add(v);
  else if (typeof v === "string") hash.add(2), hash.text(v);
  else if (typeof v === "boolean") hash.add(3), hash.add(Number(v));
  else if (Array.isArray(v)) hash.add(4), hash.add(v.length), v.forEach((x) => addJson(hash, x));
  else {
    const entries = Object.entries(v as object).filter(([, x]) => x !== undefined);
    hash.add(5), hash.add(entries.length);
    for (const [name, x] of entries) hash.text(name), addJson(hash, x);
  }
}

// ---- Cases

interface Case {
  name: string;
  /** The car it changes, where not the Scirocco */
  base?: string;
  file: unknown;
  plan?: Plan;
  /** `file` is a whole car of the game's own, not changes to one */
  whole?: boolean;
  errors?: string[];
  /** Of the whole changed profile */
  profile?: [number, number];
  /** Of `valuesOf`, for a car that the native version can read */
  car?: [number, number];
  /** Them all, for a few */
  values?: [string, number | null][];
}
const cases: Case[] = [];

function run(name: string, given: unknown, readable: boolean, inFull: boolean, plan?: Plan, base: CarSimProfile = SCIROCCO): void {
  const from = base === SCIROCCO ? {} : { base: base.id };
  const file = JSON.parse(JSON.stringify(given)) as unknown;
  const result = modSimProfile(base, file, "x", plan);
  if (!result.ok) {
    cases.push({ name, ...from, file, errors: result.errors });
    return;
  }
  const { id: _id, model: _model, bodyPlan: _plan, ...profile } = result.profile;
  const whole = new Hash();
  addJson(whole, profile);
  const made: Case = { name, ...from, file, plan, profile: whole.result() };
  if (readable) {
    const values = valuesOf(result.profile, plan);
    const hash = new Hash();
    values.forEach(([, v]) => hash.add(v));
    made.car = hash.result();
    if (inFull) made.values = values.map(([n, v]) => [n, Number.isNaN(v) ? null : v]);
  }
  cases.push(made);
}

const CAR_DIR = path.resolve(__dirname, "../../test-content/cars/pontiac-bonneville-1958");
const mod = JSON.parse(readFileSync(path.join(CAR_DIR, "mod.json"), "utf8"));
run("the Scirocco", { format: 1, profile: {} }, true, true);
run("the Bonneville", JSON.parse(readFileSync(path.join(CAR_DIR, mod.cars[0].physics.file), "utf8")), true, true, mod.cars[0].bodyPlan);

const STREET = "PhysicsTyreCompound_Road_Street";
const points = SCIROCCO.config.suspensions.front.hardpoints!;
run("a car with other parts", {
  format: 1,
  profile: {
    steerRatio: 11, fuelFlowKgS: 0.02, understeerRadPerMs2: 0.004, setupPressureRefC: 20,
    assistDials: { semi_pro: { tcLevel: 12 } },
    electronics: { absLevels: SCIROCCO.electronics!.absLevels.map((l) => l * 1.1), tcStyle: "race", tcLateralTightening: { gain: 0.2 } },
    config: {
      screenName: "Other", drivenAxle: "rear",
      chassis: { fuelTank: { z: 0.4 }, powerSteering: { rampNm: 3 }, chassisTorsion: { frontRollInertiaShare: 0.41 } },
      clutch: { launchRpm: 2500 },
      engine: { torqueByGear: [[1, 0.8], [3, 1]], airDensitySensitivity: 1 },
      gearbox: { ratios: [3, 2, 1.5, 1.2, 1, 0.8, 0.7], upshiftCutLift: false, downshift: { blip: { level: 0.4 } }, gears: { spin_upshift: false } },
      brakes: { discMaterial: "endurance-carbon", brakeByWire: true, migration: { amount: 0.02 }, padMuCurve: [[0, 0.5], [400, 1]] },
      suspensions: {
        front: { type: "SuspensionType_DoubleWishbone", actuation: "pull_rod", hardpoints: points.slice(0, 6), bumpStop: { hardStop: { rate: 9 } } },
        rear: { type: "SuspensionType_Multilink", hardpoints: points.slice(0, 7), rockerProgressivityPerM: -2 },
      },
      aero: { wings: [{ name: "VENTURI_FLOOR", heightRef: "mean", lutGH_CL_mult: [[0, 2], [0.05, 1.5], [0.1, 1]] }] },
      tyreCompounds: {
        [STREET]: {
          front: { radiusGrowthPerRadS: 0 }, rear: { width: 0.31 },
          modelData: { curve: "magic", friction_limit_angle: 0, new_combined: true },
          thermalData: { surfaceHysteresis: 0.001, tread: { wearOffWithSlip: false } },
          wetTraits: { wetGrip: 0.6, treadDepthMm: 0 },
          wear: { loadScaled: false, loadRefN: 1500 },
          rearOverride: { thermalData: { surfaceHysteresis: 0.002, coreCooling: [5, 0.2] }, camberData: { dcamber0: 2 }, pressureData: { setPsi: 31 } },
        },
      },
    },
  },
}, true, true);

// The whole file wrong
for (const file of [[], "x", {}, { format: 2, profile: {} }, { format: "1", profile: {} }, { format: 1 }, { format: 1, profile: [] }, { format: 1, profile: null }]) run("not a file", file, false, false);

run("a Scirocco with a turbo", { format: 1, profile: { turbo: true, config: { engine: { turbo: { maxBoost: 0.6, referenceRpm: 4100, gamma: 1.8, spoolUpS: 0.5, spoolRefRpm: 4900, spoolDownS: 0.2, displayMaxBoostBar: 0.9 } } } } }, true, true);

const SMALL = { maxBoost: 0.2, referenceRpm: 2600, gamma: 2.1, spoolUpS: 0.3, spoolRefRpm: 3100, spoolDownS: 0.15, displayMaxBoostBar: 0.4 };
const EXTRA = { ...SMALL, maxBoost: 0.5, referenceRpm: 5200, throttleInBoostLaw: true };
run("a Scirocco with three turbos", { format: 1, profile: { turbo: true, config: { engine: { turbo: EXTRA, extraTurbos: [SMALL, EXTRA] } } } }, true, true);
run("turbos switched off", { format: 1, profile: { turbo: false, config: { engine: { turbo: EXTRA, extraTurbos: [SMALL] } } } }, true, false);
run("more turbos without a first", { format: 1, profile: { turbo: true, config: { engine: { extraTurbos: [SMALL] } } } }, true, false);
for (const extraTurbos of [[], SMALL, null, [1], [SMALL, { ...SMALL, spoolUpS: 0 }], [{ ...SMALL, other: 1 }], Array.from({ length: 8 }, () => SMALL), Array.from({ length: 9 }, () => SMALL)])
  run("lists of turbos", { format: 1, profile: { turbo: true, config: { engine: { turbo: EXTRA, extraTurbos } } } }, false, false);
for (const ffbReferenceNm of [450, 0, -1, "600"]) run("the steering's full torque", { format: 1, profile: { config: { chassis: { ffbReferenceNm } } } }, false, false);

// Made up: a few places of the car, or ones it may add, get a value that is mostly right
let state = 12345;
const random = (): number => {
  state ^= state << 13;
  state ^= state >>> 17;
  state ^= state << 5;
  return (state >>> 0) / 4294967296;
};
const pick = <T>(from: readonly T[]): T => from[Math.floor(random() * from.length)];
type Place = (string | number)[];

interface Found {
  at: Place;
  value: unknown;
}
function collect(value: unknown, at: Place, places: Found[] = []): Found[] {
  if (at.length > 0) places.push({ at, value });
  if (typeof value === "object" && value !== null && !Array.isArray(value)) for (const [k, v] of Object.entries(value)) collect(v, [...at, k], places);
  else if (Array.isArray(value) && typeof value[0] === "object" && !Array.isArray(value[0])) value.forEach((v, i) => collect(v, [...at, i], places));
  return places;
}
const places = collect(SCIROCCO, []);
const TYRE: Place = ["config", "tyreCompounds", STREET];
const TURBO = { maxBoost: 0.6, referenceRpm: 4100, gamma: 1.8, spoolUpS: 0.5, spoolRefRpm: 4900, spoolDownS: 0.2, displayMaxBoostBar: 0.9 };
const additionsFor = (TYRE: Place): [Place, unknown[]][] => [
  [["fuelFlowKgS"], [0.02, 0, "x"]], [["setupPressureRefC"], [20, -1]], [["aiMaxKerbRiseM"], [0.1, true]], [["steerRatio"], [12, 0]],
  [["speedProfile", "muLoadExp"], [0.1, 0, -0.1]], [["speedProfile", "other"], [1]],
  [["config", "clutch", "launchRpm"], [3000, 0, -1, "3000"]],
  [["config", "engine", "torqueByGear"], [[[1, 0.5], [2, 1]], [[1, 1]], [[2, 1], [1, 1]], [[1, -1], [2, 1]], [[1, 1], [2]], Array.from({ length: 33 }, (_, i) => [i, 1]), Array.from({ length: 32 }, (_, i) => [i, 1])]],
  [["config", "engine", "turbo"], [TURBO, { ...TURBO, throttleInBoostLaw: true }, { ...TURBO, throttleInBoostLaw: 1 }, { ...TURBO, gamma: -1, maxBoost: 0 }, { ...TURBO, spoolUpS: 0 }, { ...TURBO, spoolDownS: 0 }, { ...TURBO, antiLag: {} }, { maxBoost: 1 }, 1]],
  [["config", "chassis", "fuelTank"], [{ y: 1 }, { x: 1 }, 3]],
  [["config", "suspensions", "front", "rockerProgressivityPerM"], [0, 20, -20, 20.5, -21, "1"]],
  [["config", "suspensions", "rear", "rockerProgressivityPerM"], [3]],
  [["config", "suspensions", "rear", "bumpStop", "hardStop"], [{ rate: 1 }, { range: 0, other: 1 }]],
  [["config", "suspensions", "rear", "steerJacking"], [true]],
  [[...TYRE, "thermalData", "surfaceHysteresis"], [0.001, -0.001]],
  [[...TYRE, "wear", "other"], [1]],
  [[...TYRE, "rearOverride", "modelData"], [{ Fz0: 3000 }, { Fz0: 0 }, { Dy0: "1" }, { other: 1 }, { dyCurve: [[0, 1], [100, 0.9]] }, 5, { slip_ratio_limit: 0 }]],
  [[...TYRE, "rearOverride", "thermalData"], [{ optimalTempC: [60, 70] }, { optimalTempC: [60] }, { tread: { grainGain: 1 } }, { surfaceHysteresis: 1 }]],
  [[...TYRE, "rearOverride", "wear"], [{ curve: [[0, 1], [2, 1]] }]],
  [[...TYRE, "rearOverride"], [1, {}, []]],
  [["config", "brakes", "handbrakeTorqueNm"], [900, 0]],
  [["config", "nothing"], [1, null]], [["nothing"], [1]], [["id"], ["y"]], [["model"], ["y"]], [["bodyPlan"], [[[0, 1]]]], [["config", "chassis", "bodyPlan"], [[[0, 1], [1, 2]]]],
  [["config", "tyreCompounds", "PhysicsTyreCompound_GT3_Soft"], [{}]],
];
const MISTAKES: unknown[] = [null, true, "word", [], {}, 0, -1, [1], [1, 2], [[1, 2], [0, 3]], [[1, 2], [3, 4]], { other: 1 }, [null], Array.from({ length: 4097 }, () => 1)];
/** Where any number will do, for a car that is then read */
const isPlain = (at: Place) => !["ers", "hybridDials", "plankOutline", "performanceModes", "assistDials", "autopilotTc", "autopilotAbs", "hasErs", "hasDrs", "id"].some((n) => at.includes(n));

/** Another one of the same kind */
function changed(value: unknown): unknown {
  if (typeof value === "number") return Number((value * (0.5 + random()) + (random() < 0.1 ? 0.1 : 0)).toPrecision(6));
  if (typeof value === "boolean") return random() < 0.5;
  if (Array.isArray(value)) {
    // Curves stay in order: each x is scaled alike
    if (Array.isArray(value[0])) {
      const k = 0.5 + random();
      return value.map((row: number[]) => row.map((v, i) => (i === 0 ? v * k : changed(v))));
    }
    return value.map(changed);
  }
  if (typeof value === "object") return Object.fromEntries(Object.entries(value as object).filter(() => random() < 0.5).map(([k, v]) => [k, changed(v)]));
  return value;
}

function put(root: Record<string, unknown>, at: Place, value: unknown): void {
  let here = root as Record<string | number, unknown>;
  at.slice(0, -1).forEach((name, i) => {
    const inside = here[name];
    if (typeof inside !== "object" || inside === null) here[name] = typeof at[i + 1] === "number" ? [] : {};
    here = here[name] as Record<string | number, unknown>;
  });
  const last = at[at.length - 1];
  if (typeof last === "number") for (let i = 0; i < last; i++) (here as unknown as unknown[])[i] ??= {};
  here[last] = value;
}

function makeUp(count: number, places: Found[], additions: [Place, unknown[]][], base?: CarSimProfile): void {
for (let n = 0; n < count; n++) {
  const profile: Record<string, unknown> = {};
  let plain = true;
  const mistakes = n % 3 === 0 ? 0 : 0.35;
  for (let i = 0; i < 1 + Math.floor(random() * 8); i++) {
    if (random() < 0.25) {
      const [at, values] = pick(additions);
      put(profile, at, pick(values));
      continue;
    }
    const place = pick(places);
    plain &&= isPlain(place.at) && typeof place.value !== "object";
    put(profile, place.at, random() < mistakes ? pick(MISTAKES) : changed(place.value));
  }
  run(`made up ${n}`, { format: 1, profile }, plain, false, undefined, base);
}
}
makeUp(600, places, additionsFor(TYRE));
// Every number of the car below 0, some places at a time
const negative = (v: unknown): unknown => (Array.isArray(v) ? v.map((x, i) => (Array.isArray(x) ? [x[0], -1] : i === 0 ? -1 : x)) : -1);
const numbers = places.filter(({ value: v }) => typeof v === "number" || (Array.isArray(v) && typeof v[0] !== "object") || (Array.isArray(v) && Array.isArray(v[0]) && v[0].length === 2));
for (let i = 0; i < numbers.length; i += 30) {
  const profile = {};
  for (const { at, value } of numbers.slice(i, i + 30)) put(profile, at, negative(value));
  run(`below 0, from ${i}`, { format: 1, profile }, false, false);
}
// The edges of the rules, one at a time
const EDGES: [Place, unknown][] = [
  ...[-20, -20.01, 20, 20.01].map((v): [Place, unknown] => [["config", "suspensions", "rear", "rockerProgressivityPerM"], v]),
  ...[0, 1, 0.999, -0.1].map((v): [Place, unknown] => [["config", "chassis", "frontWeightFraction"], v]),
  ...[10, 50, 100, 150, 200, 250].map((v): [Place, unknown] => [["config", "chassis", "totalMassKg"], v]),
  ...["unsprungMassFront", "unsprungMassRear"].flatMap((n) => [200, 400, 900].map((v): [Place, unknown] => [["config", "chassis", n], v])),
  ...[{ setPsi: 30 }, {}, { optimalPsi: 1, setPsi: 2, other: 3 }].map((v): [Place, unknown] => [[...TYRE, "rearOverride", "pressureData"], v]),
  ...numbers.filter(({ value: v }) => typeof v === "number").map(({ at }): [Place, unknown] => [at, 0]),
];
for (const [at, value] of EDGES) {
  const profile = {};
  put(profile, at, value);
  run(`${at.join(".")} = ${JSON.stringify(value)}`, { format: 1, profile }, false, false);
}
// A car of the game's own with everything that one may have, and one with no more than it must
const OPTIONAL: [Place, unknown][] = [
  ...Object.entries({ fuelTank: { y: -0.1, z: -0.7 }, chassisTorsion: { torsionalStiffnessNmPerDeg: 21000, torsionalDampingNmsPerDeg: 310, frontRollInertiaShare: 0.43, maxTwistDeg: 1.9 },
    steerComplianceDegPerKN: 0.11, ffbMechanicalTrailM: 0.021, ffbReferenceNm: 710, powerSteering: { steeringRatio: 15, deadbandNm: 0.4, rampNm: 2.1, maxRatio: 5, speedFadeMs: [7, 31] },
    bodyPlan: [[0.4, 2], [0.8, 1], [0.7, -2]] }).map(([n, v]): [Place, unknown] => [["config", "chassis", n], v]),
  ...["front", "rear"].flatMap((axle, i) => [
    ...Object.entries({ camberComplianceDegPerKN: 0.12 + i, latToeComplianceDegPerKN: 0.03 + i, longToeComplianceDegPerKN: 0.07 + i, rockerProgressivityPerM: 1.4 + i })
      .map(([n, v]): [Place, unknown] => [["config", "suspensions", axle, n], v]),
    ...Object.entries({ packerGap: 0.003 + i, damper: 2100 + i, risingDamper: 51000 + i, reboundElasticShare: 0.51 + i, reboundDamperShare: 0.17 + i, hardStop: { range: 0.02 + i, rate: 3e5 + i } })
      .map(([n, v]): [Place, unknown] => [["config", "suspensions", axle, "bumpStop", n], v]),
    [["config", "suspensions", axle, "heave", "progressiveRate"], 120 + i] as [Place, unknown],
    ...Object.entries({ fastReboundThresholdMs: 0.11 + i, heaveFastThresholdMs: 0.12 + i, heaveFastReboundThresholdMs: 0.13 + i })
      .map(([n, v]): [Place, unknown] => [["config", "suspensions", "dampers_controller", axle, n], v]),
  ]),
  [["config", "engine", "torqueByGear"], [[1, 0.7], [3, 1]]], [["config", "engine", "airDensitySensitivity"], 0.9],
  ...Object.entries({ downshiftTimeS: 0.21, upshiftCutS: 0.07, upshiftNeutralS: 0.04, upshiftCutLift: true,
    downshift: { neutralS: 0.05, clutchReleaseS: 0.06, clutchHomeS: 0.2, blip: { level: 0.6, riseS: 0.03 }, overRevRpm: 130 } }).map(([n, v]): [Place, unknown] => [["config", "gearbox", n], v]),
  [["config", "gearbox", "gears", "brake_downshift_rpm"], 4100], [["config", "gearbox", "gears", "spin_upshift"], true],
  [["config", "clutch", "launchRpm"], 3300], [["config", "clutch", "antiStall"], true],
  [["config", "differential", "halfshaft"], { stiffnessNmPerRad: 9100, dampingNmsPerRad: 12 }],
  ...Object.entries({ migration: { amount: 0.02, rampStart: 0.3, exponent: 1.7 }, brakeByWire: false, handbrakeTorqueNm: 1900, discMaterial: "endurance-steel", padMuCurve: [[0, 0.3], [300, 0.5]],
    discStartTempC: 210, garageDiscTempC: 31, discThicknessMm: { front: 31, rear: 27 }, ductShare: 0.8, rearDuctShare: 0.6 }).map(([n, v]): [Place, unknown] => [["config", "brakes", n], v]),
  ...Object.entries({ dragCentreY: 0.2, towDragMult: 0.9, sideForceSlopeArea: 2.2, sideForcePosZ: -0.3 }).map(([n, v]): [Place, unknown] => [["config", "aero", n], v]),
  [[...TYRE, "front", "radiusGrowthPerRadS"], 1.1e-5], [[...TYRE, "rear", "radiusGrowthPerRadS"], 1.2e-5],
  ...Object.entries({ curve: "brush", dyCurve: [[0, 1.4], [6000, 1.1]], dxCurve: [[0, 1.5], [6000, 1.2]], brakeDxMod: 0.04, friction_limit_angle: 8.3, curveFullness: 0.3, peakSlipLoadGain: 0.2,
    peakSlipLoadRefN: 3100, peakSlipPressureGain: 0.15, combinedExponent: 1.8, longStiffnessMult: 1.3, speedSensitivity: 0.004, rollingResistanceSpeedSq: 1e-6, rollingResistanceSlipGain: 0.6,
    rollingResistanceSlipMax: 2.4, trailShare: 0.16 }).map(([n, v]): [Place, unknown] => [[...TYRE, "modelData", n], v]),
  ...Object.entries({ subsurfaceHeatCapacity: 5100, surfaceToSubsurfaceTransfer: 210, subsurfaceToCoreTransfer: 120, frictionHeatToSubsurface: 0.31, slipHeatAtPeak: true, rollingHeatToSubsurface: 0.52,
    surfaceHysteresis: 0.003, roadConductance: 410, stripCamberShift: 0.8, pressureHeat: { slipGain: 0.3, crownGain: 0.7 }, dryOverheatSensitivity: 0.9, heatHistoryLoss: 0.07,
    tread: { grainGain: 0.1, grainGamma: 0.9, blisterGain: 0.2, blisterGamma: 1.1, wearOffWithSlip: true },
    rimGas: { rimHeatCapacityJK: 9100, gasHeatCapacityJK: 41, rimBrakeOverlapAreaM2: 0.14, discToRimEmissivity: 0.53, discToRimConvectionWK: [1.6, 0.4], rimToAmbientConvectionWK: [8, 0.9],
      rimToGasConductanceWK: 14, carcassToGasConductanceWK: 22, carcassVolumeStretchPerPsi: 0.0021 } }).map(([n, v]): [Place, unknown] => [[...TYRE, "thermalData", n], v]),
  ...Object.entries({ setPsi: 29, blanketC: 61, pressureRollingGain: 0.6, pressureGripLossPerPsi: 0.005 }).map(([n, v]): [Place, unknown] => [[...TYRE, "pressureData", n], v]),
  [[...TYRE, "camberData", "dcamberLut"], [[-4, 1.02], [0, 1], [4, 0.9]]],
  [[...TYRE, "wetTraits"], { dryGrip: 0.91, wetGrip: 0.7, clearMm: 2.1, treadDepthMm: 5, tempShiftC: -12, dryWearScale: 2, dryHeatScale: 1.4, wetWearScale: 0.6 }],
  [[...TYRE, "wear"], { curve: [[0, 1], [90, 0.8]], loadScaled: true, loadRefN: 3900 }], [[...TYRE, "flatSpotSoftness"], 1.6],
  [[...TYRE, "rearOverride"], { modelData: { Fz0: 3456, trailShare: 0.12 }, camberData: { camberGain: 0.3 }, pressureData: { setPsi: 27 }, thermalData: { rollingHeatToSubsurface: 0.41 } }],
  [["steerRatio"], 14], [["fuelLPerS1000Rpm"], 0.004], [["fuelFlowKgS"], 0.019],
  [["electronics", "tcLateralTightening"], { gain: 0.2, exponent: 1.5, floor: 0.5 }], [["electronics", "tcStyle"], "race"],
];
for (const name of ["everything", "no more than it must"]) {
  for (const type of ["SuspensionType_DoubleWishbone", "SuspensionType_Strut"]) {
    const profile = JSON.parse(JSON.stringify(SCIROCCO)) as Record<string, unknown>;
    // Of different widths, as the rear tyre's load depends on it
    put(profile, [...TYRE, "rear", "width"], 0.29);
    put(profile, ["config", "suspensions", "rear", "type"], type);
    for (const [at, value] of OPTIONAL) {
      put(profile, at, value);
      if (name === "everything") continue;
      let holder = profile;
      for (const step of at.slice(0, -1)) holder = holder[step] as Record<string, unknown>;
      delete holder[at[at.length - 1]];
    }
    // Objects that may be there in part
    if (name !== "everything") {
      put(profile, ["config", "chassis", "chassisTorsion"], { torsionalStiffnessNmPerDeg: 21000, torsionalDampingNmsPerDeg: 310 });
      put(profile, ["config", "chassis", "powerSteering"], { steeringRatio: 15, deadbandNm: 0.4, rampNm: 2.1, maxRatio: 5 });
      put(profile, ["config", "gearbox", "downshift"], { neutralS: 0.05, clutchReleaseS: 0.06, clutchHomeS: 0.2 });
      put(profile, ["config", "brakes", "migration"], { amount: 0.02, rampStart: 0.3 });
      put(profile, [...TYRE, "wetTraits"], { dryGrip: 0.91, wetGrip: 0.7, clearMm: 2.1, tempShiftC: -12, dryWearScale: 2, dryHeatScale: 1.4, wetWearScale: 0.6 });
      put(profile, [...TYRE, "wear"], { curve: [[0, 1], [90, 0.8]] });
      put(profile, [...TYRE, "thermalData", "rimGas"], {});
      put(profile, [...TYRE, "thermalData", "tread"], { grainGain: 0.1, grainGamma: 0.9, blisterGain: 0.2, blisterGamma: 1.1 });
    }
    const own = JSON.parse(JSON.stringify(profile)) as unknown as CarSimProfile;
    const values = valuesOf(own, undefined);
    const hash = new Hash();
    values.forEach(([, v]) => hash.add(v));
    cases.push({ name: `a car with ${name}, ${type}`, file: own, whole: true, car: hash.result(), values: values.map(([n, v]) => [n, Number.isNaN(v) ? null : v]) });
  }
}
// The Skyline R33: what the Scirocco has no place for (a turbo, a map of its downforce, a plank, packages for its wings)
const at33 = collect(SKYLINE, []);
const RACE: Place = ["config", "tyreCompounds", Object.keys(SKYLINE.config.tyreCompounds)[0]];
const MAP: Place = ["config", "aero", "rhMap"];
run("the R33", { format: 1, profile: {} }, true, true, undefined, SKYLINE);
{
  const map = SKYLINE.config.aero.rhMap!;
  const other = (table: number[][], k: number) => table.map((row, i) => row.map((v, j) => Number((v * k + 0.01 * i - 0.003 * j).toPrecision(6))));
  run("an R33 with other parts", { format: 1, profile: {
    setupPressureRefC: 31, steerRatio: 13,
    electronics: { tcDryRearSlide: { gain: 0.9 } },
    aeroPackagesDeg: { low_downforce: [-1, -2.5], high_downforce: [3.5, 6] },
    config: {
      engine: { torqueResponseS: { rise: 0.11, fall: 0.06 }, turbo: { maxBoost: 0.8, referenceRpm: 4300, gamma: 2.1, spoolUpS: 0.6, spoolRefRpm: 5100, spoolDownS: 0.2, displayMaxBoostBar: 1.1 } },
      aero: { plank: { y: -0.31, frontZ: 1.1, rearZ: -1.2 }, rhMap: { ...map, clA: 2.2, cdA: 1.05, frontPickupY: -0.4, rearPickupY: -0.38, rearRh: map.rearRh.map((h, i) => h + 0.001 * i), frontRh: map.frontRh.map((h, i) => h + 0.002 * i),
        cl: other(map.cl, 1.1), cd: other(map.cd, 0.9), balance: other(map.balance, 1.05), rollCl: [[0, 1], [3, 0.8]], yawBalance: [[-5, 0.02], [0, 0], [5, -0.02]], frontDelayS: 0.02, rearDelayS: 0.05, dragDelayS: 0.03 } },
    },
  } }, true, true, undefined, SKYLINE);
}
run("an R33 without its turbo", { format: 1, profile: { turbo: false } }, true, false, undefined, SKYLINE);
makeUp(240, at33, [
  ...additionsFor(RACE),
  [["config", "engine", "turbo", "antiLag"], [{ boost: 0.3, belowPlate: 0.2, minRpm: 3000 }, { boost: 1 }, true]],
  [["config", "engine", "turbo", "throttleInBoostLaw"], [true, 1]],
  [["config", "aero", "rhMap", "other"], [1]],
], SKYLINE);
for (const [at, value] of [
  ...at33.filter(({ value: v }) => typeof v === "number").map(({ at }): [Place, unknown] => [at, 0]).filter(([at]) => ["turbo", "torqueResponseS", "rhMap", "plank", "tcDryRearSlide", "aeroPackagesDeg", "setupPressureRefC"].some((n) => at.includes(n))),
  ...["rearRh", "frontRh", "cl", "cd", "balance", "rollCl", "yawCd"].flatMap((n) => [[], [0.1], [0.03, 0.03, 0.05], [[0.1]], [[0, 1], [1, 1]], "x", [[1, 2], [3]]].map((v): [Place, unknown] => [[...MAP, n], v])),
  ...["low_downforce", "balanced", "high_downforce"].flatMap((n) => [[1], [1, 2], [1, 2, 3], ["1", 2], 5].map((v): [Place, unknown] => [["aeroPackagesDeg", n], v])),
] as [Place, unknown][]) {
  const profile = {};
  put(profile, at, value);
  run(`the R33's ${at.join(".")} = ${JSON.stringify(value)}`, { format: 1, profile }, false, false, undefined, SKYLINE);
}
{
  // A car of the game's own with a turbo that keeps its boost up, and one with no more than its turbo and map
  const whole = (name: string, change: (config: Record<string, any>, car: Record<string, any>) => void) => { // eslint-disable-line @typescript-eslint/no-explicit-any
    const own = JSON.parse(JSON.stringify(SKYLINE));
    change(own.config, own);
    const values = valuesOf(own, undefined);
    const hash = new Hash();
    values.forEach(([, v]) => hash.add(v));
    cases.push({ name, file: own, whole: true, car: hash.result(), values: values.map(([n, v]) => [n, Number.isNaN(v) ? null : v]) });
  };
  whole("an R33 that keeps its boost up", (config) => Object.assign(config.engine.turbo, { throttleInBoostLaw: true, antiLag: { boost: 0.35, belowPlate: 0.25, minRpm: 3100 } }));
  whole("an R33 with less", (config, car) => {
    delete config.engine.torqueResponseS;
    delete config.aero.plank;
    delete car.electronics.tcDryRearSlide;
    for (const wing of config.aero.wings) delete wing.lutYaw_CL_mult;
    config.aero.wings[0].lutYaw_CD_mult = [[0, 1], [20, 0.7]];
  });
}
// The Skyline R32: four driven wheels, and a differential that the brakes lock
const at32 = collect(SKYLINE_4, []);
const AWD: Place = ["config", "awd"];
const BY_GEAR = [[1, 9000], [2, 4100.5], [3, 0], [6, 610]];
run("the R32", { format: 1, profile: {} }, true, true, undefined, SKYLINE_4);
run("an R32 with other parts", { format: 1, profile: { config: {
  awd: { centre: { rampNmPerRadS: 210, maxTorqueNm: 2400, maxTorqueByGear: BY_GEAR }, secondaryDiff: { power: 0.2, coast: 0.1, preload: 15, friction_faces: 2, power_ramp_deg: 50, coast_ramp_deg: 60 } },
  differential: { brakeLock: { power: { torqueNm: 80, deadZone: 0.03, fullSpin: 0.2 }, coast: { torqueNm: 20, deadZone: 0.04, fullSpin: 0.3 } } },
} } }, true, true, undefined, SKYLINE_4);
makeUp(120, at32, [
  ...additionsFor(["config", "tyreCompounds", Object.keys(SKYLINE_4.config.tyreCompounds)[0]]),
  [[...AWD, "centre", "maxTorqueByGear"], [BY_GEAR, [[1, 5], [2, 5]], [[1, -1], [2, 5]]]],
], SKYLINE_4);
for (const [at, value] of [
  ...at32.filter(({ at, value: v }) => typeof v === "number" && ["awd", "brakeLock"].some((n) => at.includes(n))).flatMap(({ at }): [Place, unknown][] => [[at, 0], [at, "1"]]),
  ...[BY_GEAR, [[1, 5]], [[2, 1], [1, 1]], [[1, -1], [2, 1]], [[-1, 1], [2, 1]], [[1, 1], [2]], 5, { "1": 5 }, Array.from({ length: 33 }, (_, i) => [i, 1]), Array.from({ length: 32 }, (_, i) => [i, 1])].map((v): [Place, unknown] => [[...AWD, "centre", "maxTorqueByGear"], v]),
  [[...AWD, "centre", "other"], 1], [[...AWD, "secondaryDiff", "maxTorqueByGear"], BY_GEAR], [AWD, 1], [["config", "differential", "brakeLock", "other"], 1],
] as [Place, unknown][]) {
  const profile = {};
  put(profile, at, value);
  run(`the R32's ${at.join(".")} = ${JSON.stringify(value).slice(0, 60)}`, { format: 1, profile }, false, false, undefined, SKYLINE_4);
}
// What another car hasn't can't be added to it
for (const [at, value] of [[AWD, SKYLINE_4.config.awd], [[...AWD, "centre", "maxTorqueByGear"], BY_GEAR], [["config", "differential", "brakeLock"], SKYLINE_4.config.differential.brakeLock]] as [Place, unknown][]) {
  const profile = {};
  put(profile, at, value);
  run(`the Scirocco with ${at.join(".")}`, { format: 1, profile }, false, false);
}
// The two GT3 cars: a power cap, gear sets, coolant, a dial for slides and an endurance car's ABS
for (const car of [AMG_GT3_SIM_PROFILE, LC_GT3_SIM_PROFILE]) {
  run(`the ${car.id}`, { format: 1, profile: {} }, true, true, undefined, car);
  makeUp(60, collect(car, []), additionsFor(["config", "tyreCompounds", Object.keys(car.config.tyreCompounds)[0]]), car);
}
// The hybrid prototype. Its energy for a lap has no limit, which a file can't say: there it is missing
{
  const { deployPerLapJ: _deploy, harvestPerLapJ: _harvest, ...ers } = LC_LMDH_SIM_PROFILE.config.ers;
  const car = { ...LC_LMDH_SIM_PROFILE, config: { ...LC_LMDH_SIM_PROFILE.config, ers } } as CarSimProfile;
  run(`the ${car.id}`, { format: 1, profile: {} }, true, true, undefined, car);
  makeUp(80, collect(car, []), additionsFor(["config", "tyreCompounds", Object.keys(car.config.tyreCompounds)[0]]), car);
}
// The Formula 1 car of 2025: its energy rules, flaps and differential
run("the lc25", { format: 1, profile: {} }, true, true, undefined, LC25_SIM_PROFILE);
makeUp(80, collect(LC25_SIM_PROFILE, []), additionsFor(["config", "tyreCompounds", Object.keys(LC25_SIM_PROFILE.config.tyreCompounds)[0]]), LC25_SIM_PROFILE);
// And of 2026, which may use all it has
{
  const { deployPerLapJ: _deploy, ...ers } = LC26_SIM_PROFILE.config.ers;
  // (through a file, which has no -0)
  const car = JSON.parse(JSON.stringify({ ...LC26_SIM_PROFILE, config: { ...LC26_SIM_PROFILE.config, ers } })) as CarSimProfile;
  run(`the ${car.id}`, { format: 1, profile: {} }, true, true, undefined, car);
  makeUp(80, collect(car, []), additionsFor(["config", "tyreCompounds", Object.keys(car.config.tyreCompounds)[0]]), car);
}
// More mistakes than are told
run("wrong everywhere", { format: 1, profile: { config: { engine: { powerCurve: Array.from({ length: 70 }, () => [1, "x"]) }, nothing: 1 } } }, false, false);

const count = (what: (c: Case) => boolean) => cases.filter(what).length;
console.error(`${cases.length} cases: ${count((c) => !!c.errors)} refused, ${count((c) => !!c.profile)} taken, of which ${count((c) => !!c.car)} read`);
console.log(`[\n${cases.map((c) => JSON.stringify(c)).join(",\n")}\n]`);
