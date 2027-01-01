/**
 * Drives for `tests/vehicle_test.cpp`: what the recordings of `trace-recorder` leave out. Barriers, wet roads, damage,
 * the clutch pedal, rough and hilly ground, and other kinds of cars. The drives and their cars are in the file, with the
 * hashes of every value in every step as the web version has it. From the repository's root:
 *
 *   npx tsx native/tools/vehicle-reference.ts > native/tests/vehicle_reference.json
 *
 * When a drive differs, `--traces "its name"` writes it as a trace to `native/traces/reference/` too (about 20 MB each;
 * without a name, all of them). With that there, the test names the values that differ and the first step.
 */
import { mkdirSync, readFileSync } from "node:fs";
import path from "node:path";
import * as THREE from "three";
import { AMG_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/AmgGt3Sim";
import { LC_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/LcGt3Sim";
import { LC25_SIM_PROFILE } from "../../src/lib/sim/f12025-car/Lc25Sim";
import { LC26_SIM_PROFILE } from "../../src/lib/sim/f12026-car/Lc26Sim";
import type { F1EnergyCircuit } from "../../src/lib/sim/f1-energy-circuits";
import { LC_LMDH_SIM_PROFILE } from "../../src/lib/sim/proto/LcLmdhSim";
import { F12007_SIM_PROFILE } from "../../src/lib/sim/f1-2007/F12007Sim";
import { KA100_KART_SIM_PROFILE } from "../../src/lib/sim/kart/Ka100Sim";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { SUZUKI_LIANA_SIM_PROFILE } from "../../src/lib/sim/road/SuzukiLianaSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import type { CarSimProfile } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { FlatGroundQuery, type GroundQuery, TrackColliderQuery, TrackWallQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { TrackSampleGroundQuery } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { VehiclePhysics, type VehicleInputs } from "../../src/lib/sim/f12026-car/VehiclePhysics";
import { kerbHitLevel } from "../../src/lib/sim/kerb-hits";
import { circuitRoadProfile } from "../../src/lib/sim/road-texture";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import { bonnevilleProfile, readVehicle } from "./trace-recorder/scenarios";
import { StateReader } from "./trace-recorder/state-reader";
import { packTrace, writeTrace } from "./trace-recorder/trace-format";

const ROOT = path.resolve(__dirname, "../..");
const TICK_S = VehiclePhysics.FIXED_DT;
/** Steps hashed together */
const CHUNK = 100;

// ---- Cars

type Loose = Record<string, unknown>;

/** A car without what the native version can't do yet, the same for both */
function simpler(profile: CarSimProfile): CarSimProfile {
  const out = JSON.parse(JSON.stringify(profile)) as CarSimProfile;
  const drop = (from: unknown, ...names: string[]) => names.forEach((n) => delete (from as Loose)[n]);
  const c = out.config;
  drop(c.engine, "outputPowerCap", "ramAirGainPerKPa", "wetPedalMap");
  drop(c.chassis, "unsprungInertiaAtHubs");
  drop(c.suspensions.front, "steerJacking");
  drop(c.aero, "cooling", "wakeSensitivity");
  for (const wing of c.aero.wings) drop(wing, "dragY");
  drop(c, "gearSets");
  drop(c.compoundSlots, "supersoft");
  // The driver's aids aren't the vehicle's
  drop(out, "enduranceAbsMaps", "tcSlipAngleDial", "cockpitDiff", "defaultOvertakingRules");
  drop(out.electronics, "tc1PeakShare");
  for (const dials of Object.values(out.assistDials ?? {})) drop(dials, "tcSlipAngleLevel");
  return out;
}

const CARS: Record<string, CarSimProfile> = {
  scirocco: simpler(VW_SCIROCCO_SIM_PROFILE),
  gt3: simpler(AMG_GT3_SIM_PROFILE),
  f1: simpler(F12007_SIM_PROFILE),
  kart: simpler(KA100_KART_SIM_PROFILE),
  r33: simpler(NISSAN_R33_SIM_PROFILE),
  r32: simpler(NISSAN_R32_SIM_PROFILE),
  liana: simpler(SUZUKI_LIANA_SIM_PROFILE),
};
/** A Scirocco with what none of them has */
CARS.odd = structuredClone(CARS.scirocco);
{
  const c = CARS.odd.config as unknown as Record<string, Loose>;
  c.drivenAxle = "rear" as never;
  Object.assign(c.brakes, { brakeByWire: true, front_bias: 0.28, garageDiscTempC: 30, migration: { amount: 0.04, rampStart: 0.2, exponent: 1.6 } });
  Object.assign(c.gearbox, { upshiftCutS: 0.05, shiftTimeS: 0.08, downshiftTimeS: 0.12, shiftTorqueFraction: 0.2 });
  for (const name of ["upshiftNeutralS", "upshiftCutLift", "downshift"]) delete c.gearbox[name];
  delete (c.gearbox.gears as Loose).brake_downshift_rpm;
  delete (c.gearbox.gears as Loose).spin_upshift;
  c.engine.torqueByGear = [[1, 0.7], [2, 0.85], [3, 1], [5, 0.95]];
  c.engine.airDensitySensitivity = 0.6;
  Object.assign(c.clutch, { launchRpm: 2600, antiStall: true });
}
/** Helper springs, dampers against roll and pitch, a heave spring with a gap, and tyres of the older kind without wear data */
CARS.sprung = structuredClone(CARS.gt3);
{
  const c = CARS.sprung.config as unknown as Record<string, Loose>;
  const damper = (k: number) => ({ slow_bump: 900 * k, fast_bump: 500 * k, slow_rebound: 1500 * k, fast_rebound: 800 * k });
  for (const end of ["front", "rear"]) {
    const axle = c.suspensions[end] as Record<string, Loose>;
    Object.assign(axle.springs, { helper_rate: 60_000, helper_range: 0.012 });
    Object.assign(axle.bumpStop, { packerGap: 0.006 });
    Object.assign(axle.heave, { rate: 40_000, gap: 0.004, progressiveRate: 900_000, packerGap: 0.012, packerRate: 70_000 });
    const dampers = (c.suspensions.dampers_controller as Record<string, Loose>)[end];
    Object.assign(dampers, { roll: damper(1), pitch: damper(1.3), heave: damper(0.8) });
  }
  for (const tyre of Object.values(c.tyreCompounds) as Record<string, Loose>[]) {
    delete tyre.wear;
    tyre.modelData.curve = "magic";
  }
}
/** A turbo with its throttle inside the boost's law that is kept up between bends, forces of the air without lags, and no plank */
CARS.blown = structuredClone(CARS.r33);
{
  const c = CARS.blown.config as unknown as Record<string, Loose>;
  Object.assign(c.engine.turbo, { throttleInBoostLaw: true, antiLag: { boost: 0.3, belowPlate: 0.6, minRpm: 3200 }, maxBoost: 0.8, displayMaxBoostBar: 1.1 });
  Object.assign(c.aero.rhMap, { frontDelayS: 0.03, rearDelayS: 0, dragDelayS: 0.08, yawBalance: [[-20, -0.04], [0, 0], [15, 0.03]], rollBalance: [[-3, 0.05], [0, 0], [4, -0.02]] });
  delete c.aero.plank;
  Object.assign(c.engine, { torqueResponseS: { rise: 0.12, fall: 0.07 } });
}
/** And wings that lose drag from the side */
{
  const aero = CARS.sprung.config.aero as unknown as Loose & { wings: Loose[] };
  for (const wing of aero.wings) Object.assign(wing, { lutYaw_CL_mult: [[0, 1], [8, 0.9], [25, 0.55]], lutYaw_CD_mult: [[0, 1], [10, 0.94], [30, 0.7]] });
  aero.plank = { y: CARS.sprung.config.aero.floorOffsetY - 0.012, frontZ: 0.9, rearZ: -1.05 };
}
/** Four driven wheels the other way round: the engine on the front ones, a coupling that holds by the gear, a rear differential that locks */
CARS.allround = structuredClone(CARS.liana);
Object.assign(CARS.allround.config, {
  awd: {
    centre: { rampNmPerRadS: 220, maxTorqueNm: 700, maxTorqueByGear: [[1, 1600], [2, 900], [4, 250]] },
    secondaryDiff: { power: 0.35, coast: 0.2, preload: 25, friction_faces: 2, power_ramp_deg: 50, coast_ramp_deg: 40 },
  },
});
CARS.allround.config.engine.powerCurve = CARS.allround.config.engine.powerCurve.map(([rpm, power]) => [rpm, power * 3]) as typeof CARS.allround.config.engine.powerCurve;
CARS.allround.config.differential.brakeLock!.coast = { torqueNm: 45, deadZone: 0.02, fullSpin: 0.15 };
/** And one whose coupled axle lets a wheel on ice spin more than any of the first axle's */
CARS.loose = structuredClone(CARS.allround);
CARS.loose.config.awd = { centre: { rampNmPerRadS: 9000, maxTorqueNm: 6000 }, secondaryDiff: { power: 0, coast: 0, preload: 0, friction_faces: 2, power_ramp_deg: 50, coast_ramp_deg: 40 } };
/** Two more turbos beside the first, each with its own lag, with the throttle inside the boost's law and without */
const [SMALL, BIG] = [
  { maxBoost: 0.25, referenceRpm: 2800, gamma: 2.2, spoolUpS: 0.25, spoolRefRpm: 3000, spoolDownS: 0.12, displayMaxBoostBar: 0.35 },
  { maxBoost: 0.55, referenceRpm: 5600, gamma: 1.6, spoolUpS: 0.9, spoolRefRpm: 5200, spoolDownS: 0.4, displayMaxBoostBar: 0.8, antiLag: { boost: 0.2, belowPlate: 0.4, minRpm: 3500 } },
];
CARS.three = structuredClone(CARS.r33);
Object.assign(CARS.three.config.engine, { extraTurbos: [SMALL, BIG] });
CARS.threeInLaw = structuredClone(CARS.blown);
Object.assign(CARS.threeInLaw.config.engine, { extraTurbos: [SMALL, { ...BIG, maxBoost: 0 }] });
/** And a coupling that lets the engine brake all four wheels, in reverse too */
CARS.braked = structuredClone(CARS.allround);
Object.assign(CARS.braked.config.awd!.centre, { overrunTorqueNm: 450 });
/** With all that `simpler` takes away: a power cap, ram air, coolant, and what is left of a wake and of damage */
CARS.amg = JSON.parse(JSON.stringify(AMG_GT3_SIM_PROFILE)) as CarSimProfile;
CARS.lc = JSON.parse(JSON.stringify(LC_GT3_SIM_PROFILE)) as CarSimProfile;
/** A hybrid whose plank wears. JSON has no infinity, which its energy for a lap is */
const clone = (profile: CarSimProfile): CarSimProfile => {
  const out = JSON.parse(JSON.stringify(profile)) as CarSimProfile;
  Object.assign(out.config.ers, { deployPerLapJ: Infinity, harvestPerLapJ: Infinity });
  return out;
};
CARS.lmdh = clone(LC_LMDH_SIM_PROFILE);
/** Another one: nothing caps its power, its motor helps by the gear and from a speed on, and its brakes work by a pipe */
CARS.hybrid = clone(LC_LMDH_SIM_PROFILE);
{
  const c = CARS.hybrid.config as unknown as Record<string, Loose>;
  delete c.engine.outputPowerCap;
  delete c.ers.mguDemandFilter;
  delete c.ers.pitLaneElectric;
  Object.assign(c.ers, { deployVsGear: [[1, 0.3], [3, 0.8], [6, 1]], torqueLut: [[0, 90], [4000, 160], [9000, 110]], coastLut: [[0, 150], [5000, 280], [9000, 200]], ERS_MAX_CHARGE: 400_000 });
  Object.assign(c.hybridDials, { minDeploySpeedKmh: 80, socTarget: 0.8 });
  c.brakes.brakeByWire = false as never;
}
/** The same on a car with a map of ride heights and a turbo, each of them larger than on any real one */
CARS.mapped = structuredClone(CARS.r33);
Object.assign(CARS.mapped.config.aero, {
  wakeSensitivity: { damageDragMult: 0.4, frontLiftWakeMult: 0.7, diffuserDraftLiftMult: 1.2 },
  cooling: { brakeDuctFrontCdAPerStep: 0.03, brakeDuctFrontClAPerStep: -0.02, brakeDuctRearCdAPerStep: 0.02, brakeDuctRearClAPerStep: -0.05, radiatorCdAPerStep: 0.05, radiatorClAPerStep: -0.04 },
});
Object.assign(CARS.mapped.config.engine, { ramAirGainPerKPa: 0.03, outputPowerCap: { curve: [[2000, 90], [5000, 210], [6500, 260], [7500, 180], [8500, 20]] } });
/** A Formula 1 car of 2025: two motors, a lap's limits on their energy, modes, and a flap on the rear wing */
CARS.lc25 = JSON.parse(JSON.stringify(LC25_SIM_PROFILE)) as CarSimProfile;
/** Another one: no motor on the turbo, lifting charges in top gear alone, modes that move the brakes' share, small limits, and an ordinary differential */
CARS.formula = structuredClone(CARS.lc25);
{
  const c = CARS.formula.config as unknown as Record<string, Loose>;
  delete c.ers.mguH;
  delete c.ers.liftHarvestEveryGear;
  Object.assign(c.ers, { deployPerLapJ: 300_000, harvestPerLapJ: 200_000, standingStartLockoutKmh: 60, ERS_MAX_CHARGE: 1_500_000 });
  Object.assign(c.performanceModes.RAC, { ebbOffset: -3, coastTorqueScale: 0.7, topGearClipHarvestW: 30_000 });
  Object.assign(c.performanceModes.PSH, { ebbOffset: 4 });
  delete c.differential.threePhase;
  delete c.engine.wetPedalMap;
  Object.assign(c.aero.rhMap.activeAero, { dClAFront: -0.3 });
  delete CARS.formula.cockpitDiff;
}
/** A Formula 1 car of 2026: more of the motor, under rules for where it may help, and flaps on both wings */
CARS.lc26 = JSON.parse(JSON.stringify(LC26_SIM_PROFILE)) as CarSimProfile;
/** A flap on wings that each work by themselves, and brakes' plates that lock otherwise than the overrun's */
CARS.winged = structuredClone(CARS.amg);
{
  const c = CARS.winged.config as unknown as Record<string, Loose>;
  Object.assign(CARS.winged, { hasDrs: true, defaultOvertakingRules: "drs-rear" });
  Object.assign(c.aero, { drsTransitionS: 0.2, drsCloseThrottle: 0.7 });
  (c.aero.wings as Loose[]).forEach((wing, i) => Object.assign(wing, { drs: { clMult: 0.6 - i * 0.05, cdMult: 0.7 + i * 0.04 } }));
  Object.assign(c.differential, { coastBraking: 0.6 });
}
/** Not for the drives by chance, which would all change with them */
const LATER = ["lc25", "lc26", "formula", "winged", "lmdh", "hybrid", "amg", "lc", "mapped", "loose", "three", "threeInLaw", "braked"];
/** In `test-content/`, so not in the file */
const BONNEVILLE = JSON.parse(JSON.stringify(bonnevilleProfile())) as CarSimProfile;

// ---- Drives

/** Seconds and values, with straight lines between them */
type Course = [number, number][];
type Slot = "soft" | "medium" | "hard" | "intermediate" | "wet";
interface Setup {
  rideHeight?: number; frontToe?: number; rearToe?: number; brakeShareSteps?: number; frontDucts?: number; rearDucts?: number; engineBraking?: number;
  engineMap?: number; coastLock?: number; powerLock?: number; automaticClutch?: boolean; automaticGearbox?: boolean; blankets?: boolean; coldStart?: boolean; wastegate?: number;
  frontDuctSteps?: number; rearDuctSteps?: number; radiatorSteps?: number;
  /** Of a hybrid's motor (kW) */
  motorDrive?: number; motorCharge?: number;
  /** The differential's dial for the middle of a corner */
  midLock?: number;
}
type Mode = "PSH" | "RAC" | "BAL" | "LIC" | "CHR";
/** A lap along the way north, over and over, with zones for the flaps */
interface Lap {
  length: number;
  /** Where the drive begins (m) */
  from: number;
  /** Shares of the lap: where the car has to have earned it, and where it begins and ends */
  zones: [number, number, number][];
  /** That it hasn't earned, by their place in the list */
  missed?: number[];
  /** Race control keeps the flaps shut, seconds from and to */
  barred?: [number, number];
  /** Straights, for flaps that need nothing earned */
  straights?: [number, number][];
}
/** What a car of 2026 is told. Times in seconds, from and to */
interface Energy {
  circuit?: F1EnergyCircuit;
  /** Where the lap's braking begins (m) */
  braking?: number[];
  session?: "race" | "practice" | "timeTrial";
  boosts?: [number, number][];
  overtakes?: [number, number][];
  share?: number;
  lowGrip?: [number, number];
  more?: [number, number];
  runUp?: number;
  standing?: boolean;
}
type Point = [number, number, number];
interface Layer {
  surface: string;
  /** Each with a texture coordinate per corner: along, across */
  faces: [Point, Point, Point, Point][];
  textured?: boolean;
}
interface Drive {
  name: string;
  car: keyof typeof CARS | "bonneville";
  seconds: number;
  tyres?: Slot;
  /** A circuit's file; flat ground without */
  track?: "hilly" | "pad";
  /** Ground made of four-sided faces in place of the flat, in layers */
  model?: Layer[];
  /** Where on it, or on the flat: metres along and to the left, the heading off the track's, and m/s */
  at?: { s?: number; lateral?: number; turn?: number; speed?: number; x?: number; z?: number };
  /** Lifts the car after placing it (m) */
  lift?: number;
  /** Of a hybrid's battery, when the drive begins */
  charge?: number;
  fuel?: number;
  setup?: Setup;
  realism?: { tyreWear?: number; tyreHeat?: number; wet?: number };
  damage?: { grip?: number[]; toe?: number[]; power?: number; drag?: number; front?: number; rear?: number };
  around?: {
    density?: number; air?: number; road?: number; wind?: [number, number, number]; waterUnder?: [number, number, number, number]; water?: number; wetness?: number;
    grip?: [number, number, number, number]; marbles?: [number, number, number, number]; wakeDrag?: number; wakeFront?: number; wakeRear?: number; spray?: number;
  };
  racing?: boolean;
  lap?: Lap;
  /** Of a Formula 1 car's battery, from a time on */
  modes?: [number, Mode][];
  energy?: Energy;
  /** When the driver presses the flaps' button */
  flaps?: number[];
  roughness?: string;
  /** Upright faces from the starting place: from x, z to x, z, and from how low to how high */
  walls?: [number, number, number, number, number, number][];
  inputs?: Partial<Record<"throttle" | "brake" | "clutch" | "handbrake" | "steer" | "ignition", Course>>;
  brakes?: [Course, Course, Course, Course];
  shifts?: [number, "up" | "down" | "neutral" | "first" | "reverse"][];
  /** Puts the car down again, back at the start, at this speed */
  again?: { at: number; speed: number; keepTyres: boolean };
  /** The driver lets the car work its clutch again */
  automaticFrom?: number;
}

const MANUAL: Setup = { automaticClutch: false, automaticGearbox: false };

const round = (x: number) => Math.round(x * 1000) / 1000;

/** A road of plates at different heights with gaps of a few centimetres between them, kerbs beside it, and run-off */
function plates(): Layer[] {
  const face = (x0: number, x1: number, z0: number, z1: number, height: (x: number, z: number) => number): Layer["faces"][number] =>
    ([[x0, z0], [x0, z1], [x1, z1], [x1, z0]] as const).map(([x, z]) => [x, round(height(x, z)), z] as Point) as Layer["faces"][number];
  const road: Layer["faces"] = [];
  const kerb: Layer["faces"] = [];
  for (let i = 0; i < 60; i++) {
    const [z0, z1] = [i * 5 - 10, i * 5 - 5];
    const step = i < 3 ? 0 : ((i * 7) % 5) * 0.014;
    for (const side of [0, 1]) road.push(face(side * 5 - 5, side * 5, z0, z1, (_, z) => step + side * (i % 3) * 0.01 + (i % 4 === 3 ? (z - z0) * 0.012 : 0)));
    for (const side of [-1, 1]) kerb.push(face(side * 5.4 - 0.5, side * 5.4 + 0.5, z0, z1, (x) => 0.03 + Math.abs(x) * 0.012));
  }
  return [{ surface: "road", faces: road }, { surface: "kerb", faces: kerb, textured: true }, { surface: "runoff", faces: [face(-60, 60, -60, 400, () => -0.03)] }];
}

const DRIVES: Drive[] = [
  {
    name: "clutch pedal, stalling and starting again", car: "bonneville", seconds: 15, setup: MANUAL,
    inputs: {
      clutch: [[0, 1], [1, 1], [2, 0.3], [2.5, 0], [4, 0], [4.1, 1], [4.4, 1], [4.6, 0], [7, 0], [7.6, 0], [8.5, 0], [8.6, 1], [10, 1], [10.5, 0.4], [11, 0.6], [12, 0], [15, 0]],
      throttle: [[0, 0], [0.5, 0.5], [4, 0.9], [4.1, 0], [4.5, 0], [4.7, 0.8], [5.5, 0.8], [5.6, 0], [8.5, 0], [9, 0.3], [12, 0.6], [15, 0.6]],
      brake: [[0, 0], [5.6, 0], [6, 1], [8, 1], [8.4, 0]],
    },
    shifts: [[4.2, "up"], [9.6, "down"]],
  },
  {
    name: "rolling start of a stalled engine", car: "r33", seconds: 10, setup: MANUAL, at: { speed: 4 },
    inputs: { clutch: [[0, 0], [2.5, 0], [2.6, 0.5], [3, 0.9], [4, 0.3], [5, 0.6], [10, 0.1]], brake: [[0, 0.5], [1, 0.5], [1.2, 0]], throttle: [[0, 0], [5, 0], [6, 0.7], [10, 0.7]] },
    automaticFrom: 8,
  },
  {
    name: "clutch that opens before stalling", car: "f1", seconds: 8, setup: MANUAL,
    inputs: { throttle: [[0, 0], [1, 0], [2, 0.5], [4, 1], [5, 0]], brake: [[0, 1], [0.8, 1], [0.9, 0], [5, 0], [5.2, 1], [7.4, 1], [7.5, 0]] },
    shifts: [[2.8, "up"], [3.2, "up"], [3.25, "up"], [4.5, "up"], [5.6, "down"], [5.9, "down"], [5.95, "down"], [6.6, "down"], [7.6, "neutral"], [7.8, "reverse"]],
  },
  {
    name: "shifts of the driver over the automatic", car: "scirocco", seconds: 16,
    inputs: { throttle: [[0, 1], [6, 1], [6.1, 0.4], [9, 0.4], [9.1, 0], [10.5, 0], [10.6, 1]], brake: [[0, 0], [12, 0], [12.2, 0.7], [14.5, 0.7], [14.6, 0]] },
    shifts: [[2, "up"], [2.05, "up"], [5, "down"], [6.5, "up"], [7.6, "down"], [8, "neutral"], [8.7, "first"], [11, "down"], [15.2, "neutral"], [15.4, "reverse"], [15.7, "first"]],
  },
  {
    name: "reverse, neutral and spinning wheels", car: "bonneville", seconds: 12, around: { grip: [0.5, 0.5, 0.3, 0.3] },
    inputs: { throttle: [[0, 0], [0.3, 0], [0.5, 1], [2.5, 1], [2.6, 0], [4.5, 0], [4.6, 1], [10, 1], [10.1, 0.02]], brake: [[0, 0], [2.6, 0], [2.8, 0.6], [4.4, 0.6], [4.5, 0]], steer: [[0, 0], [1, 0.2], [2, 0], [6, 0], [7, -0.15], [9, 0]] },
    shifts: [[0.1, "reverse"], [4.45, "first"]],
  },
  {
    name: "front wheels over hills, handbrake and ignition", car: "scirocco", seconds: 14, track: "hilly", at: { s: 200, lateral: 2, speed: 22 }, fuel: 35, racing: true,
    inputs: { throttle: [[0, 1], [7, 1], [7.2, 0], [9, 0], [9.5, 1]], steer: [[0, 0.05], [2, 0.1], [3, -0.2], [5, 0.3], [7, -0.4], [9, 0.5], [12, 0]], handbrake: [[0, 0], [7.4, 0], [7.6, 1], [9, 1], [9.1, 0]], ignition: [[0, 1], [4, 1], [4.1, 0.4], [5, 0.4], [5.1, 1], [10, 1], [10.1, -1], [10.4, 2]] },
  },
  {
    name: "over kerbs, gravel and grass", car: "gt3", seconds: 12, track: "hilly", at: { s: 900, lateral: 5.5, turn: 0.04, speed: 45 }, fuel: 60,
    inputs: { throttle: [[0, 0.7], [4, 0.3], [8, 1]], steer: [[0, 0], [1, 0.1], [2, -0.2], [4, 0.2], [6, 0], [9, 0.3]], brake: [[0, 0], [5, 0], [5.2, 0.8], [7, 0.8], [7.1, 0]] },
    brakes: [[[0, 1], [5.4, 1], [5.5, 0.4], [5.8, 1]], [[0, 1], [5.6, 1], [5.7, 0.2], [6, 1]], [[0, 1], [5.5, 1], [5.6, 0], [5.9, 0.9], [8, 1]], [[0, 1], [6, 1], [6.1, 0.5], [6.6, 1]]],
  },
  {
    name: "along the Test Pad's kerbs", car: "kart", seconds: 10, track: "pad", at: { s: 100, lateral: 7.1, speed: 15 },
    inputs: { throttle: [[0, 0.6], [5, 1], [8, 0]], steer: [[0, 0.005], [3, -0.02], [5, 0.3], [5.4, -0.3], [6, 0]], brake: [[0, 0], [8, 0], [8.1, 0.9]] },
  },
  {
    name: "standing water", car: "scirocco", seconds: 10, tyres: "wet", at: { speed: 33 }, around: { water: 1.2, waterUnder: [0, 2.5, 0.4, 3.5], air: 14, road: 16, spray: 0.7, wetness: 0.9 },
    inputs: { throttle: [[0, 0.4], [6, 1], [8, 0]], steer: [[0, 0], [1, 0.1], [3, -0.15], [5, 0.2], [7, 0]], brake: [[0, 0], [8, 0], [8.2, 1]] },
  },
  {
    name: "dry tyres in the wet", car: "gt3", seconds: 8, at: { speed: 50 }, around: { water: 0.6, air: 12, road: 13 }, realism: { wet: 0.75 },
    inputs: { throttle: [[0, 0.3], [5, 0.6]], steer: [[0, 0], [1, 0.05], [3, -0.06], [5, 0.02]], brake: [[0, 0], [6, 0], [6.1, 0.5]] },
  },
  {
    name: "damp road", car: "liana", seconds: 8, at: { speed: 25 }, around: { wetness: 0.5, air: 8, road: 9, density: 1.28 },
    inputs: { throttle: [[0, 1]], steer: [[0, 0], [2, 0.3], [5, -0.3], [7, 0]], brake: [[0, 0], [7, 0], [7.1, 0.6]] },
  },
  {
    name: "damage, wind and another car's wake", car: "f1", seconds: 9, at: { speed: 55 }, fuel: 40,
    damage: { grip: [1, 0.8, 0.95, 1], toe: [0.004, -0.01, 0.002, 0], power: 0.7, drag: 1.2, front: 0.6, rear: 0.85 },
    around: { wind: [8, 0.5, -11], wakeDrag: 0.7, wakeFront: 0.75, wakeRear: 0.9, spray: 0.3, grip: [1.02, 0.97, 1.01, 0.96], marbles: [0, 0.8, 0.1, 1], air: 35, road: 52, density: 1.1 },
    inputs: { throttle: [[0, 1], [5, 1], [5.1, 0]], steer: [[0, 0], [2, 0.05], [4, -0.05], [6, 0.08]], brake: [[0, 0], [5.1, 0], [5.3, 1], [6.5, 0.3], [8, 0]] },
  },
  {
    name: "along a barrier and into its end", car: "bonneville", seconds: 7, at: { speed: 25 },
    walls: [[4, 8, 4, 40, -0.2, 1], [4, 40, 3.8, 60, -0.2, 1], [0.3, 78, 0.3, 90, -0.2, 1], [-30, 100, 30, 100, 0, 1.2], [-8, 60, -8.2, 100, 0.1, 0.9]],
    inputs: { throttle: [[0, 0.5]], steer: [[0, -0.12], [1, 0], [2, 0.02]] },
  },
  {
    name: "through corners of barriers at speed", car: "gt3", seconds: 4, at: { speed: 80 }, around: { grip: [0.7, 0.7, 0.7, 0.7] },
    walls: [[-3, 30, 2, 31, -0.5, 2], [2, 31, 2.1, 60, -0.5, 2], [-20, 60, 20, 61, -0.5, 2], [-20, 5, -20, 60, 0, 1], [0, 4.6, 0.2, 4.6, 0, 0.1]],
    inputs: { throttle: [[0, 1]], steer: [[0, 0.05]] },
  },
  {
    name: "spinning into a barrier backwards", car: "kart", seconds: 6, at: { speed: 22 },
    walls: [[-6, -40, -6, 40, 0, 1], [-6, 40, 25, 45, 0, 1], [10, 45, 10, -40, 0, 1]],
    inputs: { steer: [[0, 0], [0.5, 1], [2, -1], [4, 1]], throttle: [[0, 1]], handbrake: [[0, 0], [0.6, 1], [1.5, 0]] },
  },
  {
    name: "dropped from two metres", car: "liana", seconds: 4, lift: 2, at: { speed: 12 }, inputs: { throttle: [[0, 0.5]], steer: [[0, 0.3]] },
  },
  {
    name: "on slabs of concrete", car: "r33", seconds: 8, at: { speed: 40, x: 262, z: 85 }, roughness: "sebring",
    inputs: { throttle: [[0, 0.8], [5, 0]], brake: [[0, 0], [5, 0], [5.2, 0.5]], steer: [[0, 0], [2, 0.08], [4, -0.05]] },
  },
  {
    name: "tyres worn, overheated and flat", car: "r33", seconds: 14, at: { speed: 35 }, realism: { tyreWear: 60, tyreHeat: 0.5 }, racing: true, around: { road: 60, air: 40 },
    inputs: { throttle: [[0, 1], [5, 1], [5.1, 0], [8, 1]], brake: [[0, 0], [5, 0], [5.2, 1], [7.6, 1], [7.8, 0]], steer: [[0, 0], [1, 0.5], [4, 0.6], [5, 0], [8, 0], [9, -0.7]] },
  },
  {
    name: "a race car's tyres worn and overheated", car: "gt3", seconds: 12, at: { speed: 60 }, realism: { tyreWear: 80 }, racing: true, around: { road: 60, air: 40 },
    inputs: { throttle: [[0, 1], [6, 1], [6.1, 0], [9, 1]], brake: [[0, 0], [6, 0], [6.2, 1], [8.6, 1], [8.8, 0]], steer: [[0, 0], [1, 0.3], [5, 0.35], [6, 0], [9, 0], [10, -0.4]] },
    again: { at: 10.5, speed: 30, keepTyres: true },
  },
  {
    name: "another setup", car: "gt3", seconds: 10, at: { speed: 20 }, fuel: 20,
    setup: { rideHeight: 0.012, frontToe: -0.002, rearToe: 0.003, brakeShareSteps: -4, frontDucts: 0.6, rearDucts: 1.4, engineBraking: 1.5, engineMap: 5, coastLock: 11, powerLock: 1, blankets: false, coldStart: true },
    inputs: { throttle: [[0, 0.8], [5, 0.5], [5.1, 0], [8, 0.9]], brake: [[0, 0], [5.2, 0], [5.4, 0.6], [7.5, 0.6], [7.7, 0]], steer: [[0, 0.1], [3, -0.1], [8, 0.15]] },
    again: { at: 9, speed: 0, keepTyres: false },
  },
  {
    name: "cold on blankets, softer throttle", car: "f1", seconds: 9, tyres: "medium", setup: { blankets: true, coldStart: true, engineMap: 4, coastLock: 1, powerLock: 12, brakeShareSteps: 5 },
    inputs: { throttle: [[0, 0.6], [4, 1], [6, 0]], steer: [[0, 0], [3, 0.1], [6, 0]], brake: [[0, 0], [6, 0], [6.1, 1]] },
  },
  {
    name: "from a standstill to a halt", car: "kart", seconds: 12, inputs: { throttle: [[0, 1], [7, 1], [7.1, 0]], brake: [[0, 0], [7.5, 0], [7.6, 1]], steer: [[0, 0], [3, 0.3], [5, 0]] },
  },
  {
    name: "a family car through its gears", car: "liana", seconds: 25, setup: { engineMap: 3 }, inputs: { throttle: [[0, 1], [12, 1], [12.1, 0], [13, 0], [13.1, 0.35], [20, 1]], brake: [[0, 0], [13.5, 0]], steer: [[0, 0], [14, 0], [16, 0.2], [22, 0.6]] },
  },
  {
    // Too slow a gear stops the engine, and the wheels turn it again in a lower one
    name: "engine started by rolling", car: "odd", seconds: 6, setup: MANUAL, at: { speed: 9 },
    inputs: { clutch: [[0, 0]], brake: [[0, 0.1], [1.2, 0.35], [1.7, 0.35], [1.8, 0]], throttle: [[0, 0], [4, 0], [4.5, 0.6]] },
    shifts: [[0.1, "up"], [0.4, "up"], [0.7, "up"], [2.1, "down"], [2.4, "down"], [2.7, "down"], [3, "down"]],
  },
  {
    name: "engine started by rolling, with the pedal", car: "bonneville", seconds: 8, setup: MANUAL, at: { speed: 7 },
    inputs: { clutch: [[0, 0], [2.2, 0], [2.3, 0.5], [2.6, 0.5], [4, 0.2]], brake: [[0, 0.1], [1.5, 0.4], [2, 0.4], [2.1, 0]], throttle: [[0, 0], [5, 0], [5.5, 0.6]] },
    shifts: [[0.1, "up"], [0.6, "up"], [2.3, "down"], [2.8, "down"]],
  },
  {
    name: "shift up, then lifting off", car: "odd", seconds: 9,
    inputs: { throttle: [[0, 0.7], [3, 0.7], [5.5, 0], [8, 0], [8.2, 1]], brake: [[0, 0], [7, 0], [8, 0.1]] }, shifts: [[1.6, "up"], [2.2, "up"], [2.8, "up"]],
  },
  {
    name: "shifts down against the automatic", car: "f1", seconds: 8, at: { speed: 40 },
    inputs: { throttle: [[0, 1]], steer: [[0, 0.02]] }, shifts: [[0.5, "down"], [1.5, "down"], [2.4, "down"], [3.2, "down"], [4.1, "down"], [5, "down"], [6.2, "down"], [7.1, "down"]],
  },
  {
    name: "round a barrier that bends inwards", car: "odd", seconds: 5, at: { speed: 34 },
    walls: Array.from({ length: 14 }, (_, i) => {
      const at = (k: number) => [2.2 - 60 * (1 - Math.cos(k * 0.14)), 12 + 60 * Math.sin(k * 0.14)].map((x) => Math.round(x * 100) / 100);
      return [...at(i), ...at(i + 1), -0.4, 0.9] as [number, number, number, number, number, number];
    }),
    inputs: { throttle: [[0, 1]], steer: [[0, 0.08]] },
  },
  {
    name: "across slabs and over their edges", car: "sprung", seconds: 9, at: { speed: 42, x: -580, z: 330, turn: 1.3 }, roughness: "sebring",
    inputs: { throttle: [[0, 0.5]], steer: [[0, 0.02], [4, -0.03]] },
  },
  {
    name: "springs with helpers, over hills", car: "sprung", seconds: 12, track: "hilly", at: { s: 400, lateral: 4, speed: 45 }, fuel: 50,
    inputs: { throttle: [[0, 0.8], [5, 0], [7, 1]], brake: [[0, 0], [5, 0], [5.2, 1], [6.6, 0.3], [7, 0]], steer: [[0, 0.1], [2, -0.3], [4, 0.2], [7, 0], [8, 0.6], [10, -0.5]] },
  },
  {
    name: "springs with helpers, dropped", car: "sprung", seconds: 4, lift: 0.6, at: { speed: 15 }, inputs: { throttle: [[0, 0.5]], steer: [[0, 0.4]] },
  },
  {
    name: "older tyres, cold", car: "sprung", seconds: 10, at: { speed: 45 }, racing: true, realism: { tyreWear: 60, tyreHeat: 1 }, around: { road: 5, air: 2 }, setup: { blankets: false, coldStart: true },
    inputs: { throttle: [[0, 1], [5, 1], [5.1, 0], [7, 1]], brake: [[0, 0], [5.1, 0], [5.3, 1], [6.8, 0]], steer: [[0, 0.5], [2, -0.6], [4, 0.1], [7, 0.5]] },
  },
  {
    name: "older tyres, hot", car: "sprung", seconds: 16, at: { speed: 60 }, racing: true, realism: { tyreWear: 60 }, around: { road: 60, air: 42 },
    inputs: { throttle: [[0, 1]], steer: [[0, 0.4], [5, 0.7], [10, -0.7], [13, 0]], handbrake: [[0, 0]] },
  },
  {
    name: "steps in the road, slowly", car: "scirocco", seconds: 12, model: plates(), at: { speed: 4, x: -1.5 },
    inputs: { throttle: [[0, 0.3], [8, 0.5]], steer: [[0, 0], [2, 0.6], [4, -0.8], [7, 0.5], [9, -0.3]] },
  },
  {
    name: "steps in the road, fast", car: "gt3", seconds: 6, model: plates(), at: { speed: 38, x: 1.2 },
    inputs: { throttle: [[0, 0.6], [4, 0]], steer: [[0, 0], [1, 0.12], [2, -0.2], [3, 0.1]], brake: [[0, 0], [4, 0], [4.2, 0.8]] },
  },
  {
    name: "over kerbs of a model, dropped", car: "liana", seconds: 6, model: plates(), lift: 0.4, at: { speed: 14, x: 3.6, turn: 0.12 },
    inputs: { throttle: [[0, 0.5]], steer: [[0, 0.05], [2, -0.4], [4, 0.3]] },
  },
  {
    name: "boost up and down", car: "r33", seconds: 18, at: { speed: 18 }, around: { wind: [6, 0, 3] },
    inputs: { throttle: [[0, 1], [6, 1], [6.05, 0], [7, 0], [7.05, 1], [11, 1], [11.1, 0.35], [14, 0.35], [14.1, 1]], brake: [[0, 0], [6.1, 0], [6.2, 0.7], [6.9, 0.7], [7, 0]], steer: [[0, 0], [2, 0.12], [4, -0.2], [8, 0.3], [11, -0.3], [15, 0.05]] },
  },
  {
    name: "boost kept up through bends", car: "blown", seconds: 16, at: { speed: 30 }, around: { wind: [-9, 0, 4], wakeFront: 0.8, wakeRear: 0.9, wakeDrag: 0.8 },
    inputs: { throttle: [[0, 1], [4, 1], [4.05, 0], [6.5, 0], [6.6, 0.2], [7.5, 0.6], [9, 1], [12, 0], [13, 1]], brake: [[0, 0], [4.1, 0], [4.3, 0.8], [6.3, 0.4], [6.5, 0]], steer: [[0, 0], [4.5, 0], [5.5, 0.4], [7.5, 0.5], [9, 0], [12, -0.6], [14, 0]] },
  },
  {
    name: "a turbo out of gear and in reverse", car: "blown", seconds: 9, setup: { automaticGearbox: false }, shifts: [[0.05, "neutral"], [3, "reverse"]],
    inputs: { throttle: [[0, 0.5], [0.5, 1], [1.2, 1], [1.3, 0], [2.4, 0], [3.2, 0.3], [4, 1], [6.5, 1], [6.6, 0], [8, 0], [8.1, 0.4]] },
  },
  {
    name: "low over hills with a wind from the side", car: "r33", seconds: 14, track: "hilly", at: { s: 300, lateral: -2, speed: 65 }, setup: { rideHeight: -0.02 }, around: { wind: [14, 0, 6] }, fuel: 50,
    inputs: { throttle: [[0, 1], [8, 0.4], [10, 1]], steer: [[0, 0], [2, 0.1], [4, -0.15], [7, 0.2], [10, 0]], brake: [[0, 0], [8, 0], [8.1, 0.6], [9.5, 0]] },
  },
  {
    name: "four driven wheels off the line", car: "r32", seconds: 12, around: { grip: [0.5, 0.9, 0.6, 0.35] },
    inputs: { throttle: [[0, 0], [0.3, 1], [5, 1], [5.05, 0.02], [6, 0.04], [7, 1]], steer: [[0, 0], [1, 0.3], [3, -0.5], [6, 0.4], [9, 0]] },
  },
  {
    name: "four driven wheels round bends in the wet", car: "r32", seconds: 16, tyres: "wet", track: "hilly", at: { s: 200, speed: 28 }, around: { wetness: 0.8, water: 0.4 },
    inputs: { throttle: [[0, 1], [4, 1], [4.1, 0], [6, 0], [6.2, 0.6], [9, 1]], brake: [[0, 0], [4.1, 0], [4.2, 0.03], [4.7, 0.07], [5.2, 0.12], [5.6, 0.6], [6, 0], [7, 0.06], [8, 0]], steer: [[0, 0], [2, 0.25], [4, -0.3], [7, 0.45], [11, -0.4], [14, 0]] },
  },
  {
    name: "four driven wheels in reverse and neutral", car: "r32", seconds: 9, setup: { automaticGearbox: false }, shifts: [[0.05, "reverse"], [4, "neutral"], [6, "first"]],
    inputs: { throttle: [[0, 0.2], [0.5, 1], [3.5, 1], [3.6, 0], [4.4, 0.8], [5.5, 0], [6.2, 1]], steer: [[0, 0.4], [2, -0.4], [7, 0.6]] },
  },
  {
    name: "a coupling that holds by the gear", car: "allround", seconds: 20,
    around: { grip: [0.6, 0.45, 0.9, 1] }, inputs: { throttle: [[0, 1], [9, 1], [9.05, 0], [11, 0], [11.1, 1]], brake: [[0, 0], [9.1, 0], [9.3, 0.5], [10.8, 0]], steer: [[0, 0], [2, 0.5], [5, -0.5], [9, 0.2], [12, 0.7], [16, -0.6]] },
  },
  {
    name: "a coupling that holds by the gear, in reverse", car: "allround", seconds: 7, setup: MANUAL, shifts: [[0.05, "reverse"], [3.5, "neutral"], [4.2, "first"]],
    inputs: { clutch: [[0, 1], [0.4, 1], [1.2, 0], [3.4, 0], [3.5, 1], [4.4, 1], [5, 0]], throttle: [[0, 0.5], [1, 0.9], [3.4, 0], [4.4, 0.8]], steer: [[0, -0.5], [5, 0.5]] },
  },
  {
    name: "ice under one wheel of the axle that is coupled", car: "loose", seconds: 14, around: { grip: [1.3, 1.3, 0.06, 1] },
    inputs: { throttle: [[0, 1]] },
  },
  {
    name: "three turbos up and down", car: "three", seconds: 16, at: { speed: 18 },
    inputs: { throttle: [[0, 1], [5, 1], [5.05, 0], [6, 0], [6.05, 1], [9, 1], [9.1, 0.35], [11, 0.35], [11.1, 1]], brake: [[0, 0], [5.1, 0], [5.2, 0.6], [5.9, 0.6], [6, 0]], steer: [[0, 0], [2, 0.1], [4, -0.1], [8, 0]] },
    again: { at: 14, speed: 45, keepTyres: true },
  },
  {
    name: "three turbos with the wastegate open", car: "three", seconds: 9, at: { speed: 30 }, setup: { wastegate: 0.7 },
    inputs: { throttle: [[0, 1], [4, 1], [4.05, 0], [4.8, 0], [4.9, 0.6], [6, 1]] }, again: { at: 7, speed: 50, keepTyres: true },
  },
  {
    name: "three turbos in one law", car: "threeInLaw", seconds: 14, at: { speed: 25 },
    inputs: { throttle: [[0, 1], [4, 1], [4.05, 0], [6, 0], [6.1, 0.3], [8, 0.7], [10, 1]], brake: [[0, 0], [4.1, 0], [4.3, 0.7], [5.8, 0]], steer: [[0, 0], [5, 0.3], [8, -0.2], [11, 0]] },
  },
  {
    name: "a wastegate past its limit, in one law", car: "threeInLaw", seconds: 7, at: { speed: 35 }, setup: { wastegate: 0.1 },
    inputs: { throttle: [[0, 1], [3, 1], [3.05, 0.2], [5, 0.5], [6, 1]] }, again: { at: 5.5, speed: 50, keepTyres: true },
  },
  {
    name: "a wastegate above its limit", car: "blown", seconds: 5, at: { speed: 35 }, setup: { wastegate: 1.6 }, inputs: { throttle: [[0, 1], [3, 0.4], [4, 1]] },
  },
  {
    name: "four wheels braked by the engine", car: "braked", seconds: 14, around: { grip: [0.5, 0.8, 0.35, 0.6] }, at: { speed: 25 },
    inputs: { throttle: [[0, 1], [3, 1], [3.05, 0], [6, 0], [6.1, 0.02], [7, 0.04], [8, 0.06], [9, 1], [11, 0]], steer: [[0, 0], [2, 0.3], [5, -0.4], [8, 0.2], [11, 0]], handbrake: [[0, 0], [11.5, 0], [11.6, 1], [12.5, 1], [12.6, 0]] },
  },
  {
    name: "four wheels braked by the engine, backwards", car: "braked", seconds: 9, setup: MANUAL, around: { grip: [0.6, 0.6, 0.4, 0.4] }, shifts: [[0.05, "reverse"], [6, "neutral"], [6.6, "first"]],
    inputs: { clutch: [[0, 1], [0.4, 1], [1.2, 0], [5.9, 0], [6, 1], [6.8, 1], [7.4, 0]], throttle: [[0, 0.5], [1, 0.9], [3, 0.9], [3.1, 0], [5, 0.03], [6.5, 0.5]], steer: [[0, -0.3], [4, 0.4]] },
  },
  {
    // The driven wheels turn backwards in a forward gear, and the automatic clutch may not take them for fast ones
    name: "thrown backwards in gear", car: "scirocco", seconds: 6, at: { speed: -14 }, inputs: { throttle: [[0, 0], [1.5, 0], [1.7, 1], [4, 1], [4.1, 0]], steer: [[0, 0.05]] },
  },
  {
    name: "held at the limiter, and driven past it", car: "bonneville", seconds: 12, setup: MANUAL, at: { speed: 12 },
    inputs: { clutch: [[0, 0]], throttle: [[0, 1], [9, 1], [9.1, 0]] }, shifts: [[7.6, "first"]],
  },
  {
    // Its only gear turns the engine past the limiter
    name: "faster than its gear allows", car: "kart", seconds: 6, at: { speed: 48 }, inputs: { throttle: [[0, 1], [1, 1], [1.05, 0], [1.6, 0.5], [2, 1]] },
  },
  {
    // What is faster has blown up, and is put down again
    name: "faster than any car", car: "f1", seconds: 2, at: { speed: 215 }, inputs: { throttle: [[0, 1]], steer: [[0, 0.1]] },
  },
];

// ---- And some by chance, always the same

let seed = 0x2545f491;
const chance = (): number => {
  seed ^= seed << 13;
  seed ^= seed >>> 17;
  seed ^= seed << 5;
  return (seed >>> 0) / 4294967296;
};
const from = (low: number, high: number) => Math.round((low + chance() * (high - low)) * 1000) / 1000;
const pick = <T>(list: readonly T[]): T => list[Math.floor(chance() * list.length)];
const maybe = <T>(share: number, make: () => T): T | undefined => (chance() < share ? make() : undefined);
const four = (low: number, high: number): [number, number, number, number] => [from(low, high), from(low, high), from(low, high), from(low, high)];

/** Held, moved slowly, and moved at once */
function randomCourse(seconds: number, value: () => number, longest = 1.5): Course {
  const out: Course = [[0, value()]];
  let t = 0;
  for (;;) {
    t = Math.round((t + from(0.05, longest)) * 1000) / 1000;
    if (t >= seconds) return out;
    const last = out[out.length - 1][1];
    out.push([t, chance() < 0.4 ? last : value()]);
  }
}
const pedal = () => pick([0, 0, 0.02, 0.05, 0.3, 1, 1, from(0, 1)]);

function randomDrive(i: number): Drive {
  const seconds = 6;
  const shifts: Drive["shifts"] = [];
  for (let t = from(0, 1); t < seconds; t = Math.round((t + from(0.05, 1.5)) * 1000) / 1000) shifts.push([t, pick(["up", "up", "up", "up", "down", "down", "down", "neutral", "first", "reverse"] as const)]);
  const car = pick([...Object.keys(CARS).filter((name) => !LATER.includes(name)), "bonneville", "odd", "odd"]);
  const track = maybe(0.35, () => pick(["hilly", "pad"] as const));
  const manual = chance() < 0.4;
  const low = from(-0.5, 0.4);
  return {
    name: `by chance, ${i + 1}`, car, seconds, track,
    tyres: pick(["soft", "medium", "hard", "intermediate", "wet"] as const),
    at: { speed: pick([0, from(1, 8), from(8, 60), from(20, 40)]), s: from(0, 1700), lateral: from(-8, 8), turn: from(-0.2, 0.2) },
    lift: maybe(0.15, () => from(0, 1)),
    fuel: from(0, 90),
    setup: {
      ...(manual ? MANUAL : {}), rideHeight: from(-0.02, 0.02), frontToe: from(-0.005, 0.005), rearToe: from(-0.005, 0.005), brakeShareSteps: pick([-40, -3, 0, 3, 60]), frontDucts: from(0.3, 1.6), rearDucts: from(0.3, 1.6),
      engineBraking: from(0, 2), engineMap: pick([1, 1, 2, 3, 4, 5]), coastLock: from(0, 14), powerLock: from(0, 14), blankets: maybe(0.3, () => chance() < 0.5), coldStart: chance() < 0.3,
    },
    realism: maybe(0.5, () => ({ tyreWear: pick([0, 1, 50]), tyreHeat: from(0, 1), wet: from(0, 1) })),
    damage: maybe(0.4, () => ({ grip: four(0.6, 1), toe: four(-0.02, 0.02), power: from(0.3, 1), drag: from(1, 1.4), front: from(0.4, 1), rear: from(0.4, 1) })),
    around: {
      density: from(0.95, 1.3), air: from(0, 40), road: from(0, 60), wind: maybe(0.5, () => [from(-15, 15), from(-1, 1), from(-15, 15)] as [number, number, number]), water: maybe(0.3, () => from(0, 3)), waterUnder: maybe(0.2, () => [0, from(0, 3), from(0, 5), from(0, 1)] as [number, number, number, number]),
      wetness: maybe(0.2, () => from(0, 1)), grip: maybe(0.5, () => four(0.3, 1.05)), marbles: maybe(0.4, () => four(0, 1)), wakeDrag: from(0.6, 1), wakeFront: from(0.6, 1), wakeRear: from(0.6, 1), spray: from(0, 1),
    },
    racing: chance() < 0.5, roughness: maybe(0.2, () => "sebring"),
    walls: maybe(0.6, () => Array.from({ length: 12 }, () => {
      const [x, z] = [from(-25, 25), from(-5, 110)];
      const floor = low + from(-0.3, 0.6);
      return [x, z, x + from(-12, 12), z + from(-12, 12), floor, floor + from(0.1, 1.2)] as [number, number, number, number, number, number];
    })),
    inputs: {
      throttle: randomCourse(seconds, () => Math.max(pedal(), pedal())), brake: randomCourse(seconds, () => pedal() * pick([0, 0, 1])), steer: randomCourse(seconds, () => pick([0, from(-0.2, 0.2), from(-1, 1)])),
      clutch: manual || chance() < 0.2 ? randomCourse(seconds, () => pick([0, 0, 0, 1, from(0.15, 0.9)])) : undefined, handbrake: maybe(0.3, () => randomCourse(seconds, () => pick([0, 0, 0, 1]))), ignition: maybe(0.3, () => randomCourse(seconds, () => pick([1, 1, from(0, 1)]))),
    },
    brakes: maybe(0.3, () => [0, 1, 2, 3].map(() => randomCourse(seconds, () => pick([1, 1, from(0, 1)]), 0.4)) as [Course, Course, Course, Course]),
    shifts: chance() < 0.75 ? shifts : undefined,
    again: maybe(0.2, () => ({ at: from(2, 5), speed: pick([0, from(2, 50)]), keepTyres: chance() < 0.7 })),
    automaticFrom: manual ? maybe(0.3, () => from(2, 5)) : undefined,
  };
}
DRIVES.push(...Array.from({ length: 80 }, (_, i) => randomDrive(i)));
// The web's kart, dropped from a metre with a full tank, falls apart until its numbers aren't numbers
DRIVES.splice(DRIVES.findIndex((d) => d.name === "by chance, 59"), 1);
// The cars above that came later: their own drives, and by chance again
const HOT = { air: 48, road: 55 };
DRIVES.push(
  { name: "a power cap with the wheels spinning", car: "amg", seconds: 14, around: { grip: [0.5, 0.5, 0.45, 0.3] }, inputs: { throttle: [[0, 1], [9, 1], [9.05, 0.3], [11, 1]], steer: [[0, 0], [3, 0.2], [6, -0.3], [9, 0]] } },
  { name: "a power cap off the line and through the gears", car: "lc", seconds: 24, inputs: { throttle: [[0, 1], [18, 1], [18.05, 0], [20, 0], [20.1, 1]], brake: [[0, 0], [18.1, 0], [18.3, 0.8], [19.9, 0.8], [20, 0]] } },
  { name: "a power cap in reverse and out of gear", car: "lc", seconds: 9, setup: MANUAL, shifts: [[0.05, "reverse"], [4, "neutral"], [5, "first"], [7.5, "up"]], inputs: { clutch: [[0, 1], [0.4, 1], [1.2, 0], [3.9, 0], [4, 1], [5.2, 1], [6, 0]], throttle: [[0, 0.5], [1, 1], [3.8, 1], [3.9, 0], [4.2, 1], [4.8, 0.3], [5.5, 1]] } },
  { name: "coolant boils with the radiator taped", car: "amg", seconds: 60, at: { speed: 60 }, setup: { radiatorSteps: -3, frontDuctSteps: 2, rearDuctSteps: -1 }, around: HOT, inputs: { throttle: [[0, 1], [30, 1], [30.1, 0.6], [35, 1]], steer: [[0, 0.02]] } },
  { name: "coolant with hardly a radiator", car: "mapped", seconds: 30, at: { speed: 40 }, setup: { radiatorSteps: -8, frontDuctSteps: -2, rearDuctSteps: 3 }, around: { ...HOT, wind: [4, 0, -9] }, inputs: { throttle: [[0, 1]], steer: [[0, 0.03]] }, again: { at: 24, speed: 50, keepTyres: true } },
  { name: "coolant cools on fresh tyres", car: "lc", seconds: 20, at: { speed: 55 }, setup: { radiatorSteps: 4 }, around: { air: 5, wind: [0, 0, 30] }, inputs: { throttle: [[0, 1], [12, 1], [12.1, 0]] }, again: { at: 14, speed: 20, keepTyres: false } },
  { name: "damage apart from the tow", car: "amg", seconds: 12, at: { speed: 60 }, damage: { drag: 1.35, front: 0.5, rear: 0.7 }, around: { wakeDrag: 0.7, wakeFront: 0.8, wakeRear: 0.9 }, inputs: { throttle: [[0, 1], [7, 1], [7.1, 0]], brake: [[7, 0], [7.2, 0.7]], steer: [[0, 0], [2, 0.1], [5, -0.1]] } },
  { name: "damage without a tow, on a map", car: "mapped", seconds: 10, at: { speed: 60 }, damage: { drag: 1.35, front: 0.5, rear: 0.7 }, inputs: { throttle: [[0, 1]], steer: [[0, 0], [2, 0.1], [5, -0.1]] } },
  ...Array.from({ length: 24 }, (_, i): Drive => {
    const d = randomDrive(200 + i);
    return { ...d, car: (["amg", "lc", "mapped"] as const)[i % 3], setup: { ...d.setup, frontDuctSteps: from(-3, 4), rearDuctSteps: from(-3, 4), radiatorSteps: from(-9, 5) } };
  }),
);
/** The pits' road for 60 m, and then the circuit's */
const PITS: Layer[] = [
  { surface: "pitlane", faces: [[[-10, 0, -20], [-10, 0, 60], [10, 0, 60], [10, 0, -20]]] },
  { surface: "road", faces: [[[-10, 0, 60], [-10, 0, 900], [10, 0, 900], [10, 0, 60]]] },
];
const WEAVE: Course = [[0, 0], [2, 0.1], [5, -0.15], [8, 0.1], [12, 0]];
DRIVES.push(
  { name: "a hybrid off the line and through the gears", car: "lmdh", seconds: 26, fuel: 40, inputs: { throttle: [[0, 1], [18, 1], [18.05, 0], [22, 0], [22.1, 1]], brake: [[0, 0], [18.1, 0], [18.3, 1], [21.5, 0.6], [22, 0]] } },
  { name: "a hybrid's wheels spinning", car: "lmdh", seconds: 12, around: { grip: [0.5, 0.5, 0.4, 0.3] }, inputs: { throttle: [[0, 1], [9, 1], [9.05, 0.3], [11, 1]], steer: WEAVE } },
  { name: "traction control on a hybrid", car: "lmdh", seconds: 14, at: { speed: 15 }, inputs: { throttle: [[0, 1]], steer: WEAVE, ignition: [[0, 1], [1, 1], [1.1, 0.9], [2, 0.7], [2.1, 1], [3, 0.5], [3.1, 0.1], [4, 0.1], [4.2, 0.85], [6, 0.95], [6.1, 0], [6.5, 0.8], [8, 0.78], [9, 1], [10, 0.6]] } },
  { name: "a hybrid with a nearly empty battery", car: "lmdh", seconds: 20, charge: 0.01, at: { speed: 40 }, inputs: { throttle: [[0, 1], [9, 1], [9.1, 0], [12, 0], [12.1, 1]], brake: [[0, 0], [9.1, 0], [9.3, 0.5], [11.8, 0.5], [12, 0]], steer: WEAVE }, again: { at: 17, speed: 30, keepTyres: true } },
  { name: "a hybrid brakes on a full battery", car: "lmdh", seconds: 10, charge: 0.999, at: { speed: 75 }, inputs: { brake: [[0, 0], [0.2, 0.06], [1, 0.2], [2, 1], [5, 1]], steer: [[0, 0.02]] } },
  { name: "a hybrid brakes in the wet", car: "lmdh", seconds: 14, tyres: "wet", charge: 0.4, at: { speed: 65 }, around: { water: 0.5, wetness: 0.8 }, inputs: { throttle: [[0, 0], [7, 0], [7.1, 0.8]], brake: [[0, 0.1], [3, 0.5], [6.9, 0.2], [7, 0]], steer: WEAVE } },
  { name: "out of the pits on the motor", car: "lmdh", seconds: 20, model: PITS, inputs: { throttle: [[0, 0], [0.5, 0.6], [4, 0.6], [4.5, 0.12], [9, 0.12], [10, 1]] } },
  { name: "out of the pits on the motor, in a hurry", car: "lmdh", seconds: 9, model: PITS, inputs: { throttle: [[0, 1]] } },
  { name: "the motor in the pits, and a stop", car: "lmdh", seconds: 14, model: PITS, charge: 0.103, inputs: { throttle: [[0, 0.3], [3, 0.3], [3.1, 0], [6, 0.5], [9, 1]], brake: [[0, 0], [3.2, 0], [3.4, 0.5], [5.8, 0.5], [5.9, 0]] }, again: { at: 12, speed: 3, keepTyres: true } },
  { name: "a hybrid's own clutch pedal and gears", car: "lmdh", seconds: 10, setup: MANUAL, model: PITS, shifts: [[3, "up"], [5, "up"], [7, "neutral"], [8, "down"]], inputs: { clutch: [[0, 1], [0.4, 1], [2, 0], [2.9, 0], [3, 1], [3.3, 0], [7.9, 1], [8.5, 0]], throttle: [[0, 0.6], [1, 0.8], [6, 0.8], [6.1, 0], [8, 0.6]] } },
  { name: "the motor's dials turned down", car: "lmdh", seconds: 12, charge: 0.6, at: { speed: 35 }, setup: { motorDrive: 0, motorCharge: 60 }, inputs: { throttle: [[0, 1], [6, 1], [6.1, 0], [9, 0.5]], brake: [[0, 0], [6.2, 0], [6.4, 0.7], [8.8, 0.7], [9, 0]], steer: WEAVE } },
  { name: "a hybrid's plank on the road", car: "lmdh", seconds: 14, track: "hilly", at: { s: 300, speed: 60 }, fuel: 70, setup: { rideHeight: -0.018, motorDrive: 50, motorCharge: 200 }, inputs: { throttle: [[0, 1], [9, 0.5]], brake: [[0, 0], [10, 0], [10.2, 1]], steer: WEAVE } },
  { name: "a hybrid dropped on its plank", car: "lmdh", seconds: 4, lift: 0.5, at: { speed: 30 }, inputs: { throttle: [[0, 0.5]], steer: [[0, 0.2]] }, again: { at: 3, speed: 10, keepTyres: false } },
  { name: "another hybrid up and down the gears", car: "hybrid", seconds: 24, inputs: { throttle: [[0, 1], [12, 1], [12.1, 0], [16, 0], [16.1, 1]], brake: [[0, 0], [12.2, 0], [12.4, 0.8], [15.8, 0.8], [16, 0]], steer: WEAVE, ignition: [[0, 1], [17, 1], [17.1, 0.8], [19, 0.3], [19.1, 1]] } },
  ...Array.from({ length: 24 }, (_, i): Drive => {
    const d = randomDrive(300 + i);
    return { ...d, car: i % 3 === 2 ? "hybrid" : "lmdh", charge: pick([1, 0.005, from(0, 1)]), setup: { ...d.setup, motorDrive: pick([0, 20, 40, 50]), motorCharge: pick([0, 60, 170, 200]) }, ...(i % 4 === 3 ? { track: undefined, model: PITS } : {}) };
  }),
);

const LAP: Lap = { length: 900, from: 700, zones: [[0.85, 0.95, 0.2], [0.3, 0.35, 0.5], [0.3, 0.5, 0.7]] };
DRIVES.push(
  { name: "a Formula 1 car off the line", car: "lc25", seconds: 20, fuel: 35, lap: LAP, flaps: [2, 9, 12, 15], inputs: { throttle: [[0, 1], [13, 1], [13.05, 0], [16, 0], [16.1, 1]], brake: [[0, 0.4], [0.1, 0], [13.1, 0], [13.3, 1], [15.5, 0.6], [16, 0]] } },
  { name: "a Formula 1 car's modes", car: "lc25", seconds: 20, fuel: 35, charge: 0.7, at: { speed: 40 }, lap: LAP, modes: [[0, "PSH"], [4, "BAL"], [8, "LIC"], [12, "CHR"], [16, "RAC"]], flaps: [0.5, 1, 1.2, 5, 9, 13], inputs: { throttle: [[0, 1], [2, 1], [2.1, 0.5], [4, 0.5], [4.1, 1], [6, 1], [6.1, 0.7], [8, 0.7], [8.1, 1], [10, 0.4], [11, 0], [12, 0], [12.1, 1], [14, 0.6], [15, 0], [16, 1]], steer: WEAVE } },
  { name: "a Formula 1 car charges on the brakes", car: "lc25", seconds: 14, charge: 0.2, at: { speed: 85 }, inputs: { throttle: [[0, 1], [1, 1], [1.05, 0], [2, 0.03], [3, 0], [8, 0], [8.1, 1]], brake: [[0, 0], [3, 0], [3.1, 1], [5, 0.6], [6, 0.06], [7, 0.2], [8, 0]], steer: [[0, 0], [4, 0.05], [8, 0.2], [10, 0]] } },
  { name: "a Formula 1 car with an empty battery", car: "lc25", seconds: 16, charge: 0.0005, at: { speed: 50 }, modes: [[0, "PSH"]], inputs: { throttle: [[0, 1], [6, 0.6], [6.1, 0], [9, 0], [9.1, 1]] } },
  { name: "a Formula 1 car brakes on a full battery", car: "lc25", seconds: 8, charge: 1, at: { speed: 80 }, inputs: { throttle: [[0, 0], [5, 0], [5.1, 1]], brake: [[0, 0.3], [1, 0.1], [4, 0]] } },
  { name: "a Formula 1 car in the wet", car: "lc25", seconds: 14, tyres: "wet", charge: 0.4, at: { speed: 55 }, lap: LAP, flaps: [1, 2, 3, 4], around: { water: 0.5, wetness: 0.8 }, inputs: { throttle: [[0, 0.5], [4, 0.9], [7, 0], [9, 0.4]], brake: [[0, 0], [7, 0], [7.1, 0.4], [9, 0]], steer: WEAVE } },
  { name: "on a damp road the flaps still open", car: "lc25", seconds: 8, at: { speed: 70 }, lap: LAP, flaps: [0.5, 3], around: { water: 0.05, wetness: 0.2 }, inputs: { throttle: [[0, 1], [4, 0.45], [5, 0.55]] } },
  { name: "the differential's dials of a Formula 1 car", car: "lc25", seconds: 16, at: { speed: 30 }, setup: { coastLock: 9, midLock: 2, powerLock: 11 }, inputs: { throttle: [[0, 0.1], [2, 0.5], [4, 0.2], [6, 1], [12, 1], [12.1, 0]], brake: [[0, 0], [12.2, 0], [13, 0.15], [14, 0.05], [15, 1]], steer: [[0, 0.3], [5, 0.3], [6, 0.05], [12, 0], [13, 0.25]] } },
  { name: "a Formula 1 car's own clutch pedal and gears", car: "lc25", seconds: 10, setup: MANUAL, shifts: [[2, "up"], [3, "up"], [5, "up"], [7, "neutral"], [8, "down"]], inputs: { clutch: [[0, 1], [0.4, 1], [1.5, 0], [7.9, 1], [8.5, 0]], throttle: [[0, 0.6], [1, 0.8], [6, 0.8], [6.1, 0], [8, 0.6]] } },
  { name: "flaps kept shut by race control, and zones not earned", car: "lc25", seconds: 20, at: { speed: 75 }, lap: { ...LAP, missed: [1], barred: [9, 13] }, flaps: [0.5, 3, 6, 8.5, 10, 14, 16, 18], inputs: { throttle: [[0, 1]], brake: [[0, 0], [17, 0], [17.1, 0.2], [17.4, 0]] } },
  { name: "a press before the zone, and one taken back", car: "lc25", seconds: 16, at: { speed: 60 }, lap: { length: 1100, from: 300, zones: [[0.3, 0.45, 0.65], [0.8, 0.9, 1]] }, flaps: [0.2, 1, 1.5, 4.5, 8, 8.3, 9], inputs: { throttle: [[0, 1]] }, again: { at: 12, speed: 70, keepTyres: true } },
  { name: "laps of energy", car: "formula", seconds: 30, fuel: 30, charge: 0.6, at: { speed: 60 }, lap: { length: 700, from: 50, zones: [] }, modes: [[0, "RAC"], [10, "PSH"], [20, "CHR"]], inputs: { throttle: [[0, 1], [6, 1], [6.1, 0], [9, 0], [9.1, 1], [15, 1], [15.1, 0], [17, 0], [17.1, 1], [24, 0.5]], brake: [[0, 0], [7, 0], [7.2, 0.7], [8.8, 0.7], [9, 0]], steer: WEAVE } },
  { name: "another Formula 1 car's flaps and differential", car: "formula", seconds: 16, flaps: [1, 3, 5], inputs: { throttle: [[0, 1], [8, 1], [8.1, 0], [10, 0.5]], brake: [[0, 0], [8.2, 0], [8.5, 0.5], [10, 0]], steer: WEAVE } },
  { name: "a flap on wings that work by themselves", car: "winged", seconds: 16, at: { speed: 50 }, lap: LAP, flaps: [0.1, 3, 6, 9], inputs: { throttle: [[0, 1], [5, 0.65], [6, 1], [10, 0]], brake: [[0, 0], [10, 0], [10.2, 0.1], [13, 0.5]], steer: WEAVE } },
  ...Array.from({ length: 30 }, (_, i): Drive => {
    const d = randomDrive(400 + i);
    const zone = (): [number, number, number] => { const start = from(0, 1); return [(start + from(0.7, 1)) % 1, start, (start + from(0.05, 0.3)) % 1]; };
    return {
      ...d, car: (["lc25", "lc25", "formula", "lc25", "winged"] as const)[i % 5], setup: { ...d.setup, midLock: from(0, 14) },
      ...(i % 5 === 4 ? {} : { charge: pick([1, 0.0005, from(0, 1)]), modes: Array.from({ length: 4 }, (_, k): [number, Mode] => [k * 1.5, pick(["PSH", "RAC", "BAL", "LIC", "CHR"] as const)]) }),
      lap: maybe(0.8, () => ({ length: from(60, 500), from: from(0, 60), zones: Array.from({ length: pick([1, 2, 3]) }, zone), missed: maybe(0.3, () => [0]), barred: maybe(0.2, () => [2, 3] as [number, number]) })),
      flaps: Array.from({ length: 6 }, (_, k) => round(k + from(0, 0.9))),
    };
  }),
);

const LONG: Lap = { length: 2400, from: 1900, zones: [[0.85, 0.95, 0.15], [0.3, 0.35, 0.5]], straights: [[0.93, 0.12], [0.55, 0.7]] };
const RULES: F1EnergyCircuit = {
  source: "derived", recharge: { race: 1_500_000, practice: 2_500_000, timeTrial: 1_200_000 }, overtakeExtraJ: 500_000, curves: "base",
  alt1: [{ fromM: 2200, toM: 300 }], bigCut: [{ fromM: 800, toM: 1300, maxW: 350_000, timeTrialOnly: false }, { fromM: 100, toM: 400, maxW: 250_000, timeTrialOnly: true }],
  reset: [{ fromM: 1000, toM: 1100, timeTrialOnly: false }, { fromM: 1900, toM: 2300, timeTrialOnly: true }], cutRateWps: 50_000, detectionM: 1200, activationM: 1300, overtakeZones: [],
};
const MONACO: F1EnergyCircuit = { ...RULES, curves: "rev1", alt1: [], cutRateWps: 100_000 };
const BRAKES = [600, 1500, 2350];
const STOPS: Drive["inputs"] = { throttle: [[0, 1], [9, 1], [9.1, 0], [11, 0], [11.1, 0.5], [12, 1], [20, 1], [20.1, 0], [22, 0], [22.1, 1], [30, 1]], brake: [[0, 0], [9.1, 0], [9.2, 1], [11, 0.3], [11.1, 0], [20.1, 0], [20.3, 0.9], [21.8, 0.4], [22, 0]] };
DRIVES.push(
  { name: "a car of 2026 off the line", car: "lc26", seconds: 20, fuel: 60, lap: LONG, energy: { circuit: RULES, braking: BRAKES, session: "race", standing: true, boosts: [[0.5, 6]] }, flaps: [2, 9, 14], inputs: { throttle: [[0, 1], [15, 1], [15.05, 0]], brake: [[0, 0.4], [0.1, 0], [15.1, 0], [15.3, 1]] } },
  { name: "a car of 2026 without a circuit", car: "lc26", seconds: 16, charge: 0.6, at: { speed: 40 }, inputs: { throttle: [[0, 0.5], [3, 0.75], [5, 1], [12, 0], [13, 0.03]], brake: [[0, 0], [14, 0], [14.1, 1]], steer: WEAVE } },
  ...(["race", "practice", "timeTrial"] as const).map((session, i): Drive => ({
    name: `a ${session} under the rules of 2026`, car: "lc26", seconds: 34, fuel: 20, charge: [0.9, 0.5, 1][i], at: { speed: 60 }, lap: LONG, flaps: [0.5, 5, 12, 16, 24], inputs: STOPS,
    energy: { circuit: i === 1 ? MONACO : RULES, braking: BRAKES, session, boosts: [[3, 4], [14, 19], [26, 27]], overtakes: i === 0 ? [[15, 18], [25, 33]] : [[0, 99]], ...(i === 2 ? { runUp: 1950 } : {}), ...(i === 0 ? { more: [12, 25] } : {}) },
  })),
  { name: "the modes of 2026", car: "lc26", seconds: 30, charge: 0.7, at: { speed: 70 }, lap: LONG, modes: [[0, "PSH"], [6, "BAL"], [12, "LIC"], [18, "CHR"], [24, "RAC"]], energy: { circuit: RULES, braking: BRAKES, session: "race" }, inputs: { throttle: [[0, 1], [3, 0.7], [4, 0.3], [5, 0.3], [5.1, 1], [14, 1], [14.5, 0], [16, 0], [16.1, 0.5], [18, 0.5], [18.1, 1], [28, 1], [28.1, 0]], steer: WEAVE } },
  { name: "low grip under the rules of 2026", car: "lc26", seconds: 30, tyres: "intermediate", charge: 0.8, at: { speed: 65 }, lap: LONG, flaps: [0.5, 6, 12, 18, 24], around: { water: 0.3, wetness: 0.5 }, energy: { circuit: RULES, braking: BRAKES, session: "practice", lowGrip: [0, 22], boosts: [[2, 5], [7, 9], [16, 20]] }, inputs: STOPS },
  { name: "overtaking with less of its power", car: "lc26", seconds: 20, charge: 1, at: { speed: 70 }, lap: LONG, energy: { circuit: RULES, braking: BRAKES, session: "race", overtakes: [[1, 9], [12, 20]], share: 0.75 }, inputs: { throttle: [[0, 1]] } },
  { name: "a nearly empty battery in 2026", car: "lc26", seconds: 24, charge: 0.006, at: { speed: 50 }, lap: LONG, energy: { circuit: RULES, braking: BRAKES, session: "race", boosts: [[1, 20]] }, inputs: { throttle: [[0, 1], [6, 0.6], [6.1, 0], [9, 0], [9.1, 1]] }, again: { at: 14, speed: 70, keepTyres: true } },
  ...Array.from({ length: 36 }, (_, i): Drive => {
    const d = randomDrive(500 + i);
    const length = from(150, 900);
    const place = () => Math.round(from(0, length));
    const span = (): [number, number] => { const a = from(0, 5); return [a, a + from(0.3, 3)]; };
    const stretch = () => ({ fromM: place(), toM: place() });
    const zone = (): [number, number] => { const start = from(0, 1); return [start, (start + from(0.05, 0.4)) % 1]; };
    return {
      ...d, car: "lc26", setup: { ...d.setup, midLock: from(0, 14) }, charge: pick([1, 0.006, from(0, 1), from(0, 1)]),
      modes: Array.from({ length: 4 }, (_, k): [number, Mode] => [k * 1.5, pick(["PSH", "RAC", "RAC", "BAL", "LIC", "CHR"] as const)]),
      lap: { length, from: place(), zones: [[from(0, 1), ...zone()]], straights: [zone(), zone()], barred: maybe(0.2, () => [2, 3] as [number, number]) },
      flaps: Array.from({ length: 6 }, (_, k) => round(k + from(0, 0.9))),
      energy: {
        session: pick(["race", "practice", "timeTrial"] as const), braking: [place(), place()], boosts: [span(), span()], overtakes: maybe(0.6, () => [span(), span()]), share: pick([1, 0.75]),
        lowGrip: maybe(0.25, span), more: maybe(0.3, span), runUp: maybe(0.3, place), standing: pick([true, false, false]),
        circuit: maybe(0.85, () => ({
          ...RULES, recharge: { race: from(1e5, 2e6), practice: from(1e5, 2e6), timeTrial: from(1e5, 2e6) }, curves: pick(["base", "rev1"] as const), cutRateWps: pick([50_000, 100_000]),
          alt1: [stretch()], bigCut: [{ ...stretch(), maxW: pick([250_000, 350_000]), timeTrialOnly: pick([true, false]) }], reset: [stretch(), stretch()].map((w) => ({ ...w, timeTrialOnly: pick([true, false]) })),
        })),
      },
    };
  }),
);

// ---- Driving them

const TRACKS = { hilly: "native/tests/hilly_track.json", pad: "test-content/tracks/test_pad/track_data.json" };

function at(course: Course | undefined, t: number, usual: number): number {
  if (!course) return usual;
  if (t <= course[0][0]) return course[0][1];
  for (let i = 1; i < course.length; i++) {
    const [from, a] = course[i - 1];
    const [to, b] = course[i];
    if (t < to) return a + (b - a) * ((t - from) / (to - from));
  }
  return course[course.length - 1][1];
}

function inputsAt(d: Drive, t: number): VehicleInputs {
  const i = d.inputs ?? {};
  const pulled = (what: string) => d.shifts?.some(([from, which]) => which === what && t >= from && t < from + 0.04) ?? false;
  return {
    throttle: at(i.throttle, t, 0), brake: at(i.brake, t, 0), steer: at(i.steer, t, 0), clutch: at(i.clutch, t, 0), handbrake: at(i.handbrake, t, 0), ignitionCut: at(i.ignition, t, 1),
    brakeWheelScale: d.brakes && [at(d.brakes[0], t, 1), at(d.brakes[1], t, 1), at(d.brakes[2], t, 1), at(d.brakes[3], t, 1)],
    shiftUp: pulled("up"), shiftDown: pulled("down"), neutral: pulled("neutral"), drs: d.flaps?.some((from) => t >= from && t < from + 0.04) ?? false, selectGear: pulled("first") ? 1 : pulled("reverse") ? -1 : undefined,
  };
}

/** Both tell the order left, right; the web's samples have the right side first */
const swapped = (v: number[]): [number, number, number, number] => [v[1], v[0], v[3], v[2]];

/** Fields that change and that the native version keeps in another way, or doesn't have */
const LEFT_OUT = [
  // A car's orders under the rules of 2026, which the drive gives
  "vehicle.ersBoost", "vehicle.ersOvertake", "vehicle.extraRechargeJ", "vehicle.ersLowGrip", "vehicle.flapsLowGrip",
  // As `extra.`
  "vehicle.ersRunUpFillArmed",
  "vehicle.modelPosition.", "vehicle.prevVelocity.", "vehicle.wallPrev", "vehicle.lastCmdSteerRad", "vehicle.cmdSteerRateRadS", "vehicle.lastIceDriveNm", "vehicle.lastMotorDriveNm", "vehicle.iceArbPlate",
  // Compared as `aeroFrontN` and the others
  "vehicle.mapAero",
  "telemetry.clutch", "telemetry.downforceN", "telemetry.dragN", "telemetry.aeroHeight", "telemetry.AERO_BALANCE", "telemetry.LSD_LOCKING_TORQUE",
  "vehicle.stepIcePowerSumW", "vehicle.stepShaftPowerSumW", "vehicle.stepPowerSamples", "vehicle.ffbS", "vehicle.aiStepTick", "vehicle.rearKinKey", "vehicle.diffActivePhase", "vehicle.lastStepTimeS",
  "vehicle.probeElapsedS", /* in the gauge's boost and the torque */ "vehicle.extraTurboBoosts", /* of a hybrid, as `extra.` */ "vehicle.ersEnergyJ", "vehicle.mgukTorque", "vehicle.electricOnly", "vehicle.plankWearMm", "vehicle.pitEvFired", "vehicle.pitEvSteadyS", "vehicle.mguShareFiltered", "vehicle.ersOmegaStep", /* what a lap may use */ "vehicle.lapDeployJ", "vehicle.lapHarvestJ", "vehicle.lapBrakeHarvestJ", /* for telemetry */ "vehicle.plankLog", "vehicle.plankGroundRef", "vehicle.timeAccumulator", "vehicle.autoClutch", "vehicle.pitEvPrevKmh", "vehicle.wallContactStep", "vehicle.wallImpactStep", "input.",
  // As `extra.`
  "vehicle.drs", "vehicle.lastDrsZoneId", "telemetry.drs", "telemetry.DRS", "vehicle.mguHPowerW", "vehicle.standingStartLockout", "vehicle.trackProgress", "vehicle.performanceMode", "telemetry.performanceMode", /* for telemetry */ "vehicle.lapMguHHarvestJ", "vehicle.lapDirectDeployJ", "vehicle.lapFromLine",
];

/** What is hashed, besides the wheels and what `run` adds. `tests/vehicle_fields.hpp` knows them all. */
const HASHED = new Set([
  "vehicle.position.x", "vehicle.position.y", "vehicle.position.z", "vehicle.velocity.x", "vehicle.velocity.y", "vehicle.velocity.z", "vehicle.angularVelocity.x",
  "vehicle.angularVelocity.y", "vehicle.angularVelocity.z", "vehicle.quaternion.x", "vehicle.quaternion.y", "vehicle.quaternion.z", "vehicle.quaternion.w",
  "vehicle.force.x", "vehicle.force.y", "vehicle.force.z", "vehicle.torque.x", "vehicle.torque.y", "vehicle.torque.z", "vehicle.bodySpecificForce.x",
  "vehicle.bodySpecificForce.y", "vehicle.bodySpecificForce.z", "vehicle.chassisTwistRad", "vehicle.chassisTwistVelRadS", "vehicle.aeroFrontN", "vehicle.aeroDownN",
  "vehicle.aeroDragN", "vehicle.aeroYawDeg", "vehicle.rideFront", "vehicle.rideRear", "vehicle.gear", "vehicle.engineOmega", "vehicle.icePlate", "vehicle.clutchEngagement",
  "vehicle.clutchSlipNorm", "vehicle.lsdLockTorque", "vehicle.centreCouplingTorqueNm", "vehicle.coupledLockTorqueNm", "vehicle.shaftTwistMeanRad", "vehicle.shaftTwistHalfDiffRad", "vehicle.dynamicBrakeBias",
  "vehicle.iceMechanicalPowerW", "vehicle.driveshaftPowerW", "vehicle.shiftTimer", "vehicle.limiterTimer", "vehicle.sinceUpshiftS", "vehicle.sinceDownshiftS",
  "telemetry.lonG", "telemetry.latG", "telemetry.ffbTorqueNorm", "vehicle.totalMassKg", "vehicle.fuelKg", "vehicle.airDensity", "vehicle.ambientC", "vehicle.trackTempC",
  "vehicle.turboBoost", "vehicle.turboBoostBar", "vehicle.pendingShift", "vehicle.powerCapOmegaStep", "vehicle.coolantTempC", "vehicle.wallContactNow", "vehicle.wallContactPeakMs",
]);
const isHashed = (name: string) =>
  HASHED.has(name) || name.startsWith("extra.") || (name.startsWith("wheel.") && !/\.(groundRef.*|ground\.surface|name|nominalPeak.*)$/.test(name));

const bits = new DataView(new ArrayBuffer(8));
const hex = (x: number) => (x >>> 0).toString(16).padStart(8, "0");
/** The names after `--traces`, or all */
const traced = process.argv.includes("--traces") ? process.argv.slice(process.argv.indexOf("--traces") + 1) : null;
const placesDir = path.join(ROOT, "native/traces/reference");
if (traced) mkdirSync(placesDir, { recursive: true });

/** From 60 places of the lap, how far it is to the next braking (m) */
function brakingTable(braking: number[], length: number): Float32Array {
  return Float32Array.from({ length: 60 }, (_, i) => Math.min(...braking.map((at) => (at - (i * length) / 60 + 2 * length) % length)));
}

function run(d: Drive) {
  const keep = traced !== null && (traced.length === 0 || traced.includes(d.name));
  const profile = d.car === "bonneville" ? BONNEVILLE : CARS[d.car];
  let place = { x: d.at?.x ?? 0, z: d.at?.z ?? 0, heading: d.at?.turn ?? 0 };
  let height = 0;
  let ground: GroundQuery = new FlatGroundQuery(0);
  if (d.track) {
    setActiveTrack(d.track === "pad" ? "test_pad" : "hilly_track", JSON.parse(readFileSync(path.join(ROOT, TRACKS[d.track]), "utf8")) as RawTrackJson);
    const track = getActiveTrackData();
    ground = new TrackSampleGroundQuery(track);
    const p = track.getSampleAtDistance(d.at?.s ?? 0);
    const side = d.at?.lateral ?? 0;
    place = { x: p.position.x + p.binormal.x * side, z: p.position.z + p.binormal.z * side, heading: Math.atan2(p.tangent.x, p.tangent.z) + place.heading };
    height = p.position.y;
  }
  if (d.model) {
    const layers = d.model.map(({ surface, faces, textured }, i) => {
      const geometry = new THREE.BufferGeometry();
      const corners = faces.flatMap((f) => [f[0], f[1], f[2], f[0], f[2], f[3]]);
      geometry.setAttribute("position", new THREE.Float32BufferAttribute(corners.flat(), 3));
      if (textured) geometry.setAttribute("uv", new THREE.Float32BufferAttribute(corners.flatMap(([x, , z]) => [z / 6, x]), 2));
      const mesh = new THREE.Mesh(geometry);
      mesh.name = `layer ${i}`;
      mesh.userData = { surface };
      return { object: mesh };
    });
    ground = new TrackColliderQuery(layers);
  }
  const impacts: number[][] = [];
  let now = 0;
  const { lap } = d;
  const start = place.z;
  const v = new VehiclePhysics({
    ground, config: structuredClone(profile.config), bodyPlan: profile.bodyPlan, airDensity: d.around?.density ?? 1.225, ambientC: d.around?.air ?? 27, trackTempC: d.around?.road ?? 41,
    ...(lap && {
      drsZones: lap.zones.map(([detection, from, to], i) => ({ id: String(i), detection, start: from, end: to })), lapLengthM: lap.length,
      straightZones: lap.straights?.map(([start, end]) => ({ start, end })),
      locateProgress: (_: number, z: number) => ((((z - start + lap.from) / lap.length) % 1) + 1) % 1,
      drsEligibleAtDetection: (zone: { id: string }) => !(lap.missed?.includes(Number(zone.id)) ?? false),
      flapsBarred: () => lap.barred !== undefined && now >= lap.barred[0] && now < lap.barred[1],
    }),
    onEvent: (e) => { if (e.type === "WALL_IMPACT") impacts.push([e.speedMs, e.localX, e.localZ]); },
  });
  v.turbocharged = profile.turbo;
  const of2026 = profile.defaultOvertakingRules === undefined && profile.hasDrs;
  v.drsFlaps = of2026 ? "front-rear" : "rear";
  v.drsGatedByDetection = !of2026;
  if (of2026) v.flapsLowGrip = false;
  const e = d.energy ?? {};
  const during = (spans: [number, number][] | undefined, t: number) => spans?.some(([a, b]) => t >= a && t < b) ?? false;
  v.ersCircuit = e.circuit ?? null;
  v.ersSession = e.session ?? "practice";
  v.ersOvertakeShare = e.share ?? 1;
  v.ersRunUpFromM = e.runUp ?? null;
  if (e.braking && lap) {
    const table = brakingTable(e.braking, lap.length);
    v.ersBrakeAheadAt = (s) => {
      const x = ((((s % lap.length) + lap.length) % lap.length) / lap.length) * table.length;
      const i = Math.min(table.length - 1, Math.floor(x));
      return Math.max(0, table[i] - (x - i) * (lap.length / table.length));
    };
  }
  v.drsFitted = profile.hasDrs;
  if (d.walls) {
    const corners = d.walls.map(([ax, az, bx, bz, low, high]) => [ax + place.x, az + place.z, bx + place.x, bz + place.z, low + height, high + height]).flatMap(([ax, az, bx, bz, low, high]) => [ax, low, az, bx, low, bz, bx, high, bz, ax, low, az, bx, high, bz, ax, high, az]);
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute("position", new THREE.Float32BufferAttribute(corners, 3));
    v.setWalls(new TrackWallQuery([new THREE.Mesh(geometry)]));
  }
  if (d.roughness) v.roadProfile = circuitRoadProfile(d.roughness) ?? (() => { throw new Error(`no circuit ${d.roughness}`); })();

  const s = d.setup ?? {};
  v.rideHeightOffsetM = s.rideHeight ?? 0;
  v.staticToeRad = { front: s.frontToe ?? 0, rear: s.rearToe ?? 0 };
  v.ebbUser = s.brakeShareSteps ?? 0;
  v.brakeDuctScale = { front: s.frontDucts ?? 1, rear: s.rearDucts ?? 1 };
  v.engineBrakingScale = s.engineBraking ?? 1;
  v.engineMap = s.engineMap ?? 1;
  v.turboWastegateScale = s.wastegate ?? 1;
  v.motorDeployKw = s.motorDrive ?? v.motorDeployKw;
  v.regenKw = s.motorCharge ?? v.regenKw;
  v.coolingSteps = { brakeDuctFront: s.frontDuctSteps ?? 0, brakeDuctRear: s.rearDuctSteps ?? 0, radiator: s.radiatorSteps ?? 0 };
  if (s.coastLock !== undefined) v.diffEntryLevel = s.coastLock;
  if (s.powerLock !== undefined) v.diffExitLevel = s.powerLock;
  if (s.midLock !== undefined) v.diffMidLevel = s.midLock;
  v.autoClutch = s.automaticClutch ?? true;
  v.autoShift = s.automaticGearbox ?? true;
  v.tyreBlankets = s.blankets ?? null;
  v.coldGarageStart = s.coldStart ?? false;
  v.realism = { ...v.realism, tyreWearScale: d.realism?.tyreWear ?? 1, thermalGripScale: d.realism?.tyreHeat ?? 1, wetSeverity: d.realism?.wet ?? 1 };
  v.inRace = d.racing ?? false;
  if (d.tyres) v.setCompound(profile.config.compoundSlots[d.tyres]);

  const hurt = d.damage ?? {};
  for (let i = 0; i < 4; i++) {
    v.damageGrip[i] = hurt.grip?.[i] ?? 1;
    v.damageToeRad[i] = hurt.toe?.[i] ?? 0;
  }
  v.damagePowerMult = hurt.power ?? 1;
  const a = d.around ?? {};
  v.windWorld.set(...(a.wind ?? [0, 0, 0]));
  v.waterMm = a.water ?? 0;
  if (a.waterUnder) v.wheelWaterMm = [...a.waterUnder];
  v.wetness = a.wetness ?? 0;
  const front = (a.wakeFront ?? 1) * (hurt.front ?? 1);
  const rear = (a.wakeRear ?? 1) * (hurt.rear ?? 1);
  v.setAeroWakeState(
    { ...v.aeroWake, dragMultiplier: (a.wakeDrag ?? 1) * (hurt.drag ?? 1), frontDownforceMultiplier: front, rearDownforceMultiplier: rear, totalDownforceMultiplier: 0.5 * (front + rear), sprayIntensity: a.spray ?? 0 },
    a.wakeDrag ?? 1, hurt.drag ?? 1
  );
  v.setTrackEvolutionSample({ ...v.trackEvolution, trackTempC: a.road ?? 41, wheelGripMultiplier: swapped(a.grip ?? [1, 1, 1, 1]), wheelMarbleLevel: swapped(a.marbles ?? [0, 0, 0, 0]) });

  v.setFuelMass(d.fuel ?? 0);
  v.refreshStaticGeometry();
  v.reset(place.x, place.z, place.heading, d.at?.speed ?? 0);
  v.position.y += d.lift ?? 0;
  if (d.charge !== undefined) v.ersEnergyJ = d.charge * profile.config.ers.ERS_MAX_CHARGE;

  if (e.standing) v.armStandingStart();

  const strings: string[] = [];
  const reader = new StateReader(strings);
  // Objects, once there is something in them
  readVehicle(reader, v, () => null, ["flapStretchCache", "drsQueue"]);
  const own = v as unknown as { ffbSubframeSamples: number[]; stall: { stalled: boolean }; manualShift: { dir: number; gear: number; timerS: number } };
  reader.value("extra.steeringMean", () => -(own.ffbSubframeSamples.at(-1) ?? 0) + 0);
  reader.value("extra.stalled", () => own.stall.stalled);
  reader.value("extra.ownShift", () => own.manualShift.dir);
  reader.value("extra.ownShiftGear", () => own.manualShift.gear);
  reader.value("extra.ownShiftS", () => own.manualShift.timerS);
  reader.value("extra.wallContact", () => v.telemetry.wallContact);
  reader.value("extra.wallImpactMs", () => v.telemetry.wallImpactMs);
  const motor = v as unknown as { mgukTorque: number };
  reader.value("extra.battery", () => (profile.hasErs ? v.ersEnergyJ : 0));
  reader.value("extra.motorTorque", () => (profile.hasErs ? motor.mgukTorque + 0 : 0));
  const formula = profile.hasErs && !profile.config.hybridDials;
  const hidden = v as unknown as { standingStartLockout: boolean; drsQueue: unknown };
  reader.value("extra.lapDriven", () => (formula ? v.lapDeployJ : 0));
  reader.value("extra.lapCharged", () => (formula ? v.lapHarvestJ : 0));
  reader.value("extra.turboMotor", () => (formula ? v.mguHPowerW + 0 : 0));
  reader.value("extra.startsOff", () => formula && hidden.standingStartLockout);
  reader.value("extra.limited", () => v.ersClipping);
  reader.value("extra.fillsAtLine", () => (v as unknown as { ersRunUpFillArmed: boolean }).ersRunUpFillArmed);
  reader.value("extra.flaps", () => v.drsBlend);
  reader.value("extra.flapsOpening", () => v.drsOpen);
  reader.value("extra.flapsMay", () => profile.hasDrs && v.telemetry.drsAvailable);
  reader.value("extra.flapsKept", () => hidden.drsQueue !== null);
  reader.value("extra.electric", () => v.electricOnly);
  for (let k = 0; k < 4; k++) reader.value(`extra.plankWear[${k}]`, () => v.plankWearMm[k]);
  for (const w of v.wheels) {
    reader.value(`extra.${w.name}.kerbFeel`, () => kerbHitLevel(w.kerbHit, 4000));
    for (let k = 0; k < 16; k++) reader.value(`extra.${w.name}.around[${k}]`, () => w.circumferentialWear[k]);
  }
  const hashed = reader.columns.map(({ name }, i) => ({ name, i })).filter(({ name }) => isHashed(name));
  const others = reader.columns.map(({ name }, i) => ({ name, i })).filter(({ name }) => !isHashed(name) && !LEFT_OUT.some((start) => name.startsWith(start)) && !/\.(groundRef.*|ground\.surface)$/.test(name));

  const hashes: string[] = [];
  let h1 = 0x811c9dc5;
  let h2 = 0x1234567;
  const rows: Float64Array[] = [];
  const steps = Math.round(d.seconds / TICK_S);
  let first: Float64Array | null = null;
  for (let k = 0; k <= steps; k++) {
    if (k > 0) {
      const t = (k - 1) * TICK_S;
      now = t;
      const lowGrip = during(e.lowGrip && [e.lowGrip], t);
      if (of2026) v.flapsLowGrip = lowGrip;
      v.ersLowGrip = lowGrip;
      v.ersBoost = during(e.boosts, t) && v.ersCanBoost;
      v.ersOvertake = during(e.overtakes, t);
      v.extraRechargeJ = during(e.more && [e.more], t) ? 500_000 : 0;
      for (const [from, mode] of d.modes ?? []) if (t >= from) v.setPerformanceMode(mode);
      if (d.again && k - 1 === Math.round(d.again.at / TICK_S)) v.reset(place.x, place.z, place.heading, d.again.speed, d.again.keepTyres);
      if (d.automaticFrom !== undefined && t >= d.automaticFrom) v.autoClutch = true;
      v.step(TICK_S, inputsAt(d, t));
    }
    const row = new Float64Array(reader.columns.length);
    reader.read(row, 0);
    first ??= row;
    if (keep) rows.push(row);
    for (const { i } of hashed) {
      const y = row[i];
      bits.setFloat64(0, y);
      for (const word of Number.isNaN(y) ? [0x7ff80000, 0] : [bits.getUint32(0), bits.getUint32(4)]) {
        h1 = Math.imul(h1 ^ word, 0x01000193);
        h1 ^= h1 >>> 15;
        h2 = Math.imul(h2 ^ word, 0x5bd1e995);
        h2 ^= h2 >>> 13;
      }
    }
    const unknown = others.filter(({ i }) => !Object.is(row[i], first![i])).map(({ name }) => name);
    if (unknown.length > 0) throw new Error(`${d.name}: ${unknown.join(", ")} changes and isn't compared`);
    if (k % CHUNK === 0 || k === steps) hashes.push(hex(h1) + hex(h2));
  }
  if (keep) writeTrace(path.join(placesDir, `${d.name.replaceAll(/[^a-z0-9]+/gi, "-")}.lctrace`), packTrace({ scenario: d.name, description: "", ground: d.track ?? "flat", car: d.car, tickS: TICK_S, physicsVersion: 0, node: process.versions.node, v8: process.versions.v8 } as never, reader.columns, rows, strings));
  const w = v.wheels;
  console.error(`${d.name}: ${(v.speedMs * 3.6).toFixed(0)} km/h, gear ${v.gear}, ${impacts.length} impacts, wear ${Math.max(...w.map((x) => x.wear)).toFixed(3)}, flat ${Math.max(...w.map((x) => x.flatSpotSeverity)).toFixed(2)}`);
  return { drive: { ...d, place: { ...place, height }, ...(e.braking && lap ? { brakingAhead: Array.from(brakingTable(e.braking, lap.length)) } : {}) }, impacts, hashes, fields: hashed.map((f) => f.name) };
}

// PART=2/6: the second of six runs side by side, each with every sixth drive; ONLY: the drives of the cars so named
const [part, parts] = (process.env.PART ?? "1/1").split("/").map(Number);
const results = DRIVES.filter((d, i) => i % parts === part - 1 && (!process.env.ONLY || d.car === process.env.ONLY)).map(run);
const all = results[0].fields;
for (const r of results) if (r.fields.join() !== all.join()) throw new Error(`${r.drive.name} has other fields: ${r.fields.filter((f) => !all.includes(f))} ${all.filter((f) => !r.fields.includes(f))}`);
console.log(JSON.stringify({ chunk: CHUNK, fields: all, cars: CARS, drives: results.map(({ drive, impacts, hashes }) => ({ ...drive, impacts, hashes })) }));
