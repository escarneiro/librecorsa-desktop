/**
 * What the web version's suspension, brakes, steering and aerodynamic frame give, for `tests/chassis_test.cpp` to
 * compare `sim/` with: the links, pads and power steering of the game's cars as C++ data, and fingerprints of the
 * functions. From the repository's root:
 *
 *   npx tsx native/tools/chassis-reference.ts > native/tests/chassis_reference.inc
 */
import { evaluateRollAeroFactor } from "../../src/lib/sim/aero-wake";
import * as brakes from "../../src/lib/sim/brake-physics";
import { BMW_M1_PROCAR_CONFIG } from "../../src/lib/sim/classic/BmwM1ProcarConfig";
import { CHAPARRAL_2D_CONFIG } from "../../src/lib/sim/classic/Chaparral2dConfig";
import { NISSAN_R32_CONFIG } from "../../src/lib/sim/classic/NissanR32Config";
import { NISSAN_R33_CONFIG } from "../../src/lib/sim/classic/NissanR33Config";
import { PORSCHE_934_RSR_CONFIG } from "../../src/lib/sim/classic/Porsche934RsrConfig";
import { F12007_CONFIG } from "../../src/lib/sim/f1-2007/F12007Config";
import { LC25_CAR_CONFIG } from "../../src/lib/sim/f12025-car/Lc25Config";
import * as aero from "../../src/lib/sim/f12026-car/aero-road-frame";
import * as hydraulics from "../../src/lib/sim/f12026-car/brake-hydraulics";
import { F12026_CAR_CONFIG, type AeroData, type AxleSuspensionData, type CarPhysicsConfig } from "../../src/lib/sim/f12026-car/F12026CarConfig";
import { LC26_TUNED_CONFIG } from "../../src/lib/sim/f12026-car/Lc26Tune";
import * as steering from "../../src/lib/sim/f12026-car/steering-torque";
import { resolveAxleCompliance, stepWheelCompliance } from "../../src/lib/sim/f12026-car/suspension-compliance";
import { AMG_GT3_CONFIG } from "../../src/lib/sim/gt3/AmgGt3Config";
import { BMW_M6_GT3_CONFIG } from "../../src/lib/sim/gt3/BmwM6Gt3Config";
import { KA100_KART_CONFIG } from "../../src/lib/sim/kart/Ka100Config";
import { LC_LMDH_CONFIG } from "../../src/lib/sim/proto/LcLmdhConfig";
import { MTR_496R_CONFIG } from "../../src/lib/sim/proto/Mtr496rConfig";
import { ZONDA_C12R_CONFIG } from "../../src/lib/sim/proto/ZondaC12rConfig";
import { SUZUKI_LIANA_CONFIG } from "../../src/lib/sim/road/SuzukiLianaConfig";
import { VW_SCIROCCO_CONFIG } from "../../src/lib/sim/road/VwSciroccoConfig";
import { buildDoubleWishboneHardpoints, solveCornerKinematics3D, type DoubleWishboneHardpoints } from "../../src/lib/sim/suspension-kinematics";
import * as THREE from "three";
import { around, printFingerprints, within } from "./fingerprint";

const CARS: Record<string, CarPhysicsConfig> = {
  "F1": F12026_CAR_CONFIG, "LC26": LC26_TUNED_CONFIG, "LC25": LC25_CAR_CONFIG, "F1 2007": F12007_CONFIG,
  "AMG GT3": AMG_GT3_CONFIG, "M6 GT3": BMW_M6_GT3_CONFIG, "LMDh": LC_LMDH_CONFIG, "MTR": MTR_496R_CONFIG,
  "Zonda": ZONDA_C12R_CONFIG, "M1": BMW_M1_PROCAR_CONFIG, "Chaparral": CHAPARRAL_2D_CONFIG, "R32": NISSAN_R32_CONFIG,
  "R33": NISSAN_R33_CONFIG, "Porsche 934": PORSCHE_934_RSR_CONFIG, "Liana": SUZUKI_LIANA_CONFIG,
  "Scirocco": VW_SCIROCCO_CONFIG, "Kart": KA100_KART_CONFIG,
};
const cars = Object.values(CARS);

// ---- Suspension

type Point = [number, number, number];

const growthOf = (s: AxleSuspensionData): number => s.rockerProgressivityPerM ?? (s.actuation === "pull_rod" ? 1.35 : 1.15);
function suspension(points: readonly (readonly [number, number, number])[], strut: boolean, growth: number): DoubleWishboneHardpoints {
  if (points.length !== 8) throw new Error("Not all of its points are given");
  return buildDoubleWishboneHardpoints(points, true, "push_rod", { rockerProgressivityPerM: growth, isStrut: strut });
}
const suspensions: DoubleWishboneHardpoints[] = [];

console.log(`// Made by tools/chassis-reference.ts: don't edit
const ReferenceSuspension kSuspensions[] = {`);
for (const [name, car] of Object.entries(CARS)) {
  for (const end of ["front", "rear"] as const) {
    const data = car.suspensions[end];
    const strut = data.type === "SuspensionType_Strut";
    const made = suspension(data.hardpoints!, strut, growthOf(data));
    suspensions.push(made);
    const [a, b, c, d, e, f, g, h] = data.hardpoints!.map((p) => `{${p.join(", ")}}`);
    console.log(`    {"${name} ${end}",
     {.upperFront = ${a}, .upperRear = ${b}, .lowerFront = ${c}, .lowerRear = ${d},
      .upperBall = ${e}, .lowerBall = ${f}, .rackEnd = ${g}, .steeringArm = ${h},
      .strut = ${strut}, .leverageGrowth = ${growthOf(data)}},
     ${made.rackTravelPerSteerRad}},`);
  }
}
console.log("};\n");

const poseOf = (s: DoubleWishboneHardpoints, i: number): number[] => {
  const travel = i % 2 === 0 ? around(-0.09, 0.09) : around(-0.2, 0.2);
  const steer = i % 3 === 0 ? 0 : around(-0.6, 0.6);
  const k = solveCornerKinematics3D(s, travel, steer, i % 4 < 2, around(0.1, 0.4));
  return [
    k.kpiRad, k.casterRad, k.uprightCamberRad, k.wheelSteerRad, k.kingpinScrubM, k.kingpinTrailM, k.motionRatioNorm,
    k.tieRodLeverageNorm, k.contactInboardPerBump, k.contactForwardPerBump, k.hubInboardPerBump, k.hubForwardPerBump, k.steerHubDropM,
  ];
};
/** A real one with its points moved by up to `far` */
function moved(i: number): DoubleWishboneHardpoints {
  const far = within(0, 1) < 0.7 ? 0.03 : 0.3;
  const from = suspensions[i % suspensions.length];
  const points = [from.carTopFront, from.carTopRear, from.carBottomFront, from.carBottomRear, from.tyreTop, from.tyreBottom, from.carSteer, from.tyreSteer]
    .map((p) => p.map((v) => v + within(-far, far)) as Point);
  return suspension(points, within(0, 1) < 0.5, within(-1, 4));
}
let madeUp: DoubleWishboneHardpoints;

// ---- Brakes

const MATERIALS = ["carbon-ceramic", "endurance-carbon", "endurance-steel"] as const;
// Without those of a single point, as the web version fails on them when the temperature isn't a number
const PADS = cars.map((c) => c.brakes.padMuCurve).filter((c) => c !== undefined && c.length > 1) as brakes.BrakePadMuCurve[];
console.log(`const std::vector<lcd::CurvePoints> kPads = {
${PADS.map((p) => `    {${p.map(([x, y]) => `{${x}, ${y}}`).join(", ")}},`).join("\n")}
};
`);
/** Every other one with a car's own pads */
const padsOf = (i: number) => (i % 2 === 0 ? undefined : PADS[i % PADS.length]);

const HYDRAULICS = [
  { maxTorqueNm: 9000 }, { brakeByWire: true, maxTorqueNm: 1000 }, { brakeByWire: false, maxTorqueNm: 2399 }, { brakeByWire: false, maxTorqueNm: 2400 },
].map((b) => hydraulics.resolveBrakeHydraulicParams(b as CarPhysicsConfig["brakes"]));

// ---- Steering

const ASSISTS = cars.map((c) => c.chassis.powerSteering).filter((p) => p !== undefined);
console.log(`const lcd::PowerSteering kPowerSteering[] = {
${ASSISTS.map((p) => `    {.ratio = ${p.steeringRatio}, .deadband = ${p.deadbandNm}, .ramp = ${p.rampNm}, .most = ${p.maxRatio}, .fade = ${p.speedFadeMs ? `{{${p.speedFadeMs.join(", ")}}}` : "std::nullopt"}},`).join("\n")}
};
`);

/** One long */
const direction = (x: number, y: number, z: number): THREE.Vector3 => new THREE.Vector3(x, y, z).normalize();
/** Three directions square to each other, near to left, up and forward */
function frame(lean: number) {
  const y = direction(within(-lean, lean), 1, within(-lean, lean));
  const turn = within(-3, 3);
  const x = direction(Math.cos(turn), 0, Math.sin(turn));
  const z = new THREE.Vector3().crossVectors(x, y).normalize();
  x.crossVectors(y, z);
  return { x, y, z };
}

// ---- Aerodynamics

const sides = cars.map((c) => aero.resolveAeroSideForceParams(c.aero, c.chassis));
const hasWing = (a: AeroData, name: string): boolean => a.wings.some((w) => w.name === name);
console.log(`const ReferenceSideAir kSideAir[] = {
${Object.entries(CARS).map(([name, { aero: a, chassis }], i) => {
  const fields = Object.entries({
    wheelbase: chassis.wheelbase, rearWing: hasWing(a, "REAR_WING"), floor: Boolean(a.rhMap) || hasWing(a, "VENTURI_FLOOR"),
    mapDrag: a.rhMap?.cdA, bodyDrag: a.drag, area: a.sideForceSlopeArea, forwards: a.sideForcePosZ, dragHeight: a.dragCentreY,
  }).filter(([, v]) => v !== undefined).map(([k, v]) => `.${k} = ${v}`).join(", ");
  return `    {"${name}", {${fields}}, {${sides[i].slopeArea}, ${sides[i].posZ}, ${sides[i].posY}}},`;
}).join("\n")}
};
`);

const wheel = (kind: number) => {
  const flat = kind % 3 === 0;
  const n = flat ? new THREE.Vector3(0, 1, 0) : direction(within(-0.5, 0.5), 1, within(-0.5, 0.5));
  return {
    contact: { grounded: within(0, 1) < 0.8, ground: { nx: n.x, ny: n.y, nz: n.z }, hardpointWorld: { x: around(-50, 50), y: 0, z: around(-50, 50) } },
    height: around(-5, 5),
  };
};

const ABS_INPUT = () => ({
  slipLock: around(0, 0.4), effTarget: around(0.01, 0.25), wheelAccelRadS2: around(-120, 120), carDecelRadS2: around(0, 60),
  rollingRadiusM: around(0.1, 0.4), speedMs: around(0, 95), gripState: around(0, 1.1), h: around(0, 0.01),
  absRateHz: around(5, 60), absApplyShare: around(0.2, 2), absReleaseShare: around(0.1, 1), reapplyScale: around(0.5, 1.5),
  absGain: around(0, 20), absFloor: within(0, 1) < 0.8 ? within(0, 0.5) : 1, absAnticipationS: around(0, 0.1),
});

printFingerprints("chassis-reference.ts", 100_000, {
  wheelPose: (i) => poseOf(suspensions[i % suspensions.length], i),
  // A new one for each hundred, as they take long to make
  madeUpWheelPose: (i) => {
    if (i % 100 === 0) madeUp = moved(i / 100);
    return [madeUp.rackTravelPerSteerRad, ...poseOf(madeUp, i)];
  },
  suspensionFlex: (i) => {
    const flex = resolveAxleCompliance({
      camberComplianceDegPerKN: i % 5 === 0 ? 0 : around(0, 0.3), latToeComplianceDegPerKN: i % 7 === 0 ? 0 : around(0, 0.1),
      longToeComplianceDegPerKN: i % 7 === 0 ? 0 : around(0, 0.1),
    } as AxleSuspensionData, i % 3 === 0);
    const state = { camberComplianceRad: around(-0.02, 0.02), rearToeComplianceRad: around(-0.02, 0.02) };
    stepWheelCompliance(state, flex, i % 2 === 0, around(-9000, 9000), around(-9000, 9000), around(0, 0.02));
    return [flex.camberRadPerN, flex.latToeRadPerN, flex.longToeRadPerN, state.camberComplianceRad, state.rearToeComplianceRad];
  },

  padGrip: (i) => brakes.evaluateBrakePadMuFactor(around(-20, 1300), MATERIALS[i % 3], around(-0.2, 1.2), padsOf(i)),
  stepBrakeDisc: (i) => {
    const disc = brakes.createBrakeDiscState(around(-20, 1300), MATERIALS[i % 3], padsOf(i), brakes.defaultDiscThicknessMm(MATERIALS[i % 3], i % 4 < 2));
    const started = disc.muFactor;
    disc.coreTempC = around(-20, 1300);
    disc.padGlazingFactor = around(0, 1);
    disc.discThicknessMm = around(15, 38);
    const torque = around(-100, 6000);
    const spin = around(-300, 300);
    const speed = around(-10, 95);
    const air = around(-10, 45);
    const step = around(0, 0.05);
    const cooling = around(0, 2);
    const wetness = around(-0.2, 1.2);
    brakes.stepBrakeDiscThermal(disc, torque, spin, speed, air, step, MATERIALS[i % 3], cooling, wetness, padsOf(i));
    return [started, disc.surfaceTempC, disc.coreTempC, disc.padGlazingFactor, disc.muFactor, disc.discThicknessMm, disc.initialThicknessMm];
  },
  // `pow` is the system's: left to simple exponents
  frontBrakeShare: (i) => brakes.computeDynamicBrakeMigration(around(0.4, 0.7), around(-0.1, 1.1), around(0, 0.1), i % 2 === 0 ? 0 : around(0, 1), [1, 1.5, 2][i % 3]),
  stepBrakePressure: (i) => hydraulics.stepWheelHydraulicPressure(around(0, 1), i % 5 === 0 ? 0 : around(-0.1, 1.1), i % 2 === 0, HYDRAULICS[i % 4], around(-0.001, 0.02)),

  lowGripCaution: () => hydraulics.lowGripSlipScale(around(-0.1, 1.2)),
  absSlip: (i) => hydraulics.computeAbsWheelTarget({
    peakBrakeSlip: around(0, 0.3), nominalPeakBrakeSlip: around(0, 0.3), gripState: around(0, 1.1), rearLatGuard: around(0, 1),
    mapShare: i % 3 === 0 ? around(0.5, 1.2) : null, tableTarget: around(0, 0.3),
  }),
  stepAbs: (i) => {
    const currentCut = i % 4 === 0 ? 1 : around(0, 1);
    const out = { cut: -1, phase: hydraulics.ABS_VALVE_BUILD as hydraulics.AbsValvePhase };
    hydraulics.stepAbsChannelValve({ currentCut, ...ABS_INPUT() }, out);
    return [out.cut, out.phase];
  },
  tractionAim: (i) => {
    const base = around(0, 0.3);
    const known = i % 4 === 0 ? 0 : 1;
    const l = [around(0, 0.4), around(0, 0.4), around(0, 1.1), known * around(0, 0.3)];
    const r = [around(0, 0.4), around(0, 0.4), around(0, 1.1), around(0, 0.3)];
    const out = { targetScale: 0, peakDriveSlip: 0, peakSlipAngleRad: 0 };
    hydraulics.computeTcDynamicPeak(base, l[0], r[0], l[1], r[1], l[2], r[2], l[3], r[3], around(0, 0.3), out);
    return [out.targetScale, out.peakDriveSlip, out.peakSlipAngleRad];
  },

  patchHalfLength: () => steering.contactHalfLengthM(around(0.1, 0.4), around(-0.01, 0.06)),
  steeringTrail: () => steering.rackTrailShare(around(-0.2, 1.4)),
  spinFrictionArm: () => steering.spinFrictionArmM(around(-0.01, 0.15), around(-0.01, 0.2)),
  twistStiffness: () => steering.patchTwistStiffness(around(-100, 300000), around(-100, 400000), around(0, 0.6), around(0, 0.6), around(0, 0.15), around(0, 0.2)),
  stepTwist: () => steering.stepPatchTwist(around(-0.3, 0.3), around(-0.1, 0.1), around(0, 0.3), around(0, 0.15), around(0, 0.3)),
  kingpinMoment: (i) => {
    const body = frame(0.3);
    const tyre = frame(0.3);
    const steer = around(-0.6, 0.6);
    const radius = around(0.1, 0.4);
    const kin = { kpiRad: around(-0.1, 0.3), casterRad: around(-0.1, 0.3), casterTrailM: around(-0.02, 0.05), scrubRadiusM: around(-0.05, 0.1) };
    return steering.kingpinMomentNm(
      body.x, body.y, body.z, tyre.y, tyre.z, tyre.x, i % 2 === 0 ? -1 : 1, steer, radius, kin,
      around(-9000, 9000), around(-9000, 9000), around(0, 12000), around(-300, 300), around(-900, 900)
    );
  },
  driversTorque: (i) => steering.driverRackTorqueNm(around(-1500, 1500), around(-5, 60), ASSISTS[i % ASSISTS.length]),

  axleClearance: (i) => {
    const left = wheel(i);
    const right = wheel(i);
    const normal = new THREE.Vector3();
    const size = aero.axleRoadClearance({ x: around(-50, 50), y: around(-5, 5), z: around(-50, 50) }, left.contact, right.contact, left.height, right.height, normal);
    return [size, normal.x, normal.y, normal.z];
  },
  roadRoll: (i) => aero.roadRelativeRollRad(
    { x: around(-1, 1), y: around(-1.1, 1.1), z: around(-1, 1) },
    i % 3 === 0 ? { x: 0, y: 1, z: 0 } : { x: around(-0.5, 0.5), y: around(0.5, 1), z: around(-0.5, 0.5) },
    i % 3 === 0 ? { x: 0, y: 1, z: 0 } : { x: around(-0.5, 0.5), y: around(0.5, 1), z: around(-0.5, 0.5) }
  ),
  rollDownforce: () => evaluateRollAeroFactor(around(-0.3, 0.3)),
  strutScale: (i) => {
    const { contact } = wheel(i);
    const up = { x: around(-0.5, 0.5), y: around(0.1, 1), z: around(-0.5, 0.5) };
    // As VehiclePhysics calls it
    return aero.roadNormalStrutScale(contact.grounded, contact.ground, up, Math.max(0.3, up.y));
  },
  sidePush: (i) => {
    const speed = { x: around(-60, 60), y: around(-3, 3), z: around(-60, 60) };
    const turning = { x: around(-1, 1), y: around(-3, 3), z: around(-1, 1) };
    const body = frame(0.3);
    const density = around(1, 1.3);
    const side = i % 50 === 0 ? { ...sides[0], slopeArea: 0 } : sides[i % sides.length];
    const still = i % 7 === 0 ? { x: 0.3, y: 0, z: 0.3 } : speed;
    return aero.evaluateAeroSideForce(still, turning, body.x, body.y, body.z, density, side, new THREE.Vector3());
  },
  airLagShare: () => aero.convectiveAeroLagAlpha(around(-0.001, 0.02), around(1, 4), around(0, 110)),
  wingResponse: (i) => {
    const wanted = around(-1, 6);
    return aero.wagnerAeroBlend(wanted, i % 5 === 0 ? wanted : around(-1, 6));
  },
});
