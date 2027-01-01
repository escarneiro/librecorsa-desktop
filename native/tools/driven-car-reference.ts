/**
 * Drives of the whole car for `tests/driven_car_test.cpp`: the autopilot and scripted players on two circuits, with the
 * driver aids, gearbox modes, wet roads, uneven frames, the car put elsewhere, lost and stuck; laps timed on made-up
 * ways round; and braking guides. The drives are in the file, with the hashes of every value after every frame as the web
 * version has it. From the repository's root:
 *
 *   npx tsx native/tools/driven-car-reference.ts > native/tests/driven_car_reference.json
 *
 * Drives in 2 ms frames, one step each as on the native drive's thread, also have the hash of the wheel's force as the
 * web version works it out after each (`ffb-shaper.ts`), with the settings given in the file.
 *
 * Drives with a garage setup (`setup` events) put it on the car as the web's session does: the tyres' first, then the
 * chassis'.
 *
 * With `CAR=` and the model of a mod's car (its `.glb`), only the drives of the car it is made on (the R32's or the R33's), by that car: `LCD_DRIVEN_CAR_REFERENCE=` and
 * the file made then has the test check them. For personal use: nothing made from such a car goes into the repository.
 *
 * The drives are shared out among five processes of the tool (`PART=`).
 *
 * When a drive differs, `--traces "its name"` writes it as a trace to `native/traces/reference/` too. With that there, the
 * test names the values that differ and the first frame.
 */
import { spawn } from "node:child_process";
import { mkdirSync, readFileSync } from "node:fs";
import path from "node:path";
import * as THREE from "three";
import { F12026CarSim, type CarSimProfile } from "../../src/lib/sim/f12026-car/F12026CarSim";
import type { VehicleInputs } from "../../src/lib/sim/f12026-car/VehiclePhysics";
import { AMG_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/AmgGt3Sim";
import { LC26_SIM_PROFILE } from "../../src/lib/sim/f12026-car/Lc26Sim";
import { LC_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/LcGt3Sim";
import { LC25_SIM_PROFILE } from "../../src/lib/sim/f12025-car/Lc25Sim";
import { LC_LMDH_SIM_PROFILE } from "../../src/lib/sim/proto/LcLmdhSim";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { brakingGuideFor, circuitBrakingGuide } from "../../src/lib/sim/speed-profile";
import { DEFAULT_DEVICE_ASSIST_TUNING, steeringAssistSettings, type DeviceAssistTuning } from "../../src/lib/sim/steering-assist";
import { KB_STEER_RETURN_S, KB_STEER_RISE_S } from "../../src/lib/input/keyboard-steer";
import { FfbShaper, type FfbShapeSettings } from "../../src/lib/input/ffb-shaper";
import { revRangeFor } from "../../src/lib/sim/rev-range";
import { buildTelemetryPacket, chassisAngles, type TelemetryOutPacket } from "./telemetry-out-bac648e5e";
import type { LiveTunerPatch, RacingLineId, TyreSetup } from "../../src/types/f1";
import { CHASSIS_LIMITS, type ChassisSetup, DEFAULT_CHASSIS_SETUP } from "../../src/lib/sim/car-setup";
import { garageTables } from "./garage-tables";
import { getActiveSurfaceTable, getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { pitLaneWallExcluder, TrackColliderQuery, TrackWallQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { roadFacing, trackColliders } from "../../src/lib/sim/track-colliders";
import { bonnevilleProfile, profileOf } from "./trace-recorder/scenarios";
import { TrackEnvironment } from "../../src/lib/sim/track-environment";
import type { TimeOfDayId, WeatherPresetId } from "../../src/lib/sim/weather";
import { StateReader } from "./trace-recorder/state-reader";
import { packTrace, writeTrace } from "./trace-recorder/trace-format";

const ROOT = path.resolve(__dirname, "../..");
const CARS: Record<string, CarSimProfile> = { bonneville: bonnevilleProfile(), "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE, "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE, "nissan-r32-jtcc": NISSAN_R32_SIM_PROFILE, "amg-gt3": AMG_GT3_SIM_PROFILE, "lc-gt3": LC_GT3_SIM_PROFILE, "lc-lmdh": LC_LMDH_SIM_PROFILE, lc25: LC25_SIM_PROFILE, lc26: LC26_SIM_PROFILE };
const TRACKS = { pad: "test-content/tracks/test_pad/track_data.json", hilly: "native/tests/hilly_track.json", padModel: "test-content/tracks/test_pad/track_data.json" };
/** A Scirocco with what neither of them has: race-style traction control, downforce, no tyre blankets, nothing measured */
const ODD = structuredClone(VW_SCIROCCO_SIM_PROFILE) as CarSimProfile;
{
  Object.assign(ODD, { id: "odd", model: "vw-scirocco-gtx", braking: { lowG: 1.1, aeroG: 0.7, refMs: 45 } });
  delete (ODD as { understeerRadPerMs2?: number }).understeerRadPerMs2;
  Object.assign(ODD.electronics!, { tcStyle: "race" });
  // And that it raced with, so that the player's isn't the kind for cars that raced without
  ODD.assistDials.pro.tcLevel = 1;
  ODD.config.engine.powerCurve = ODD.config.engine.powerCurve.map(([rpm, power]) => [rpm, power * 3]) as typeof ODD.config.engine.powerCurve;
  ODD.config.clutch.lockRpm = 3950;
  // Starting temperatures that a cold start changes
  for (const tyre of Object.values(ODD.config.tyreCompounds)) if (tyre) tyre.pressureData.blanketC = 65;
  Object.assign(ODD.config.brakes, { garageDiscTempC: 35 });
  // What a mod may bring to the garage: cold pressures stated at another temperature, and a bar that comes off
  ODD.setupPressureRefC = 30;
  ODD.config.suspensions.rear.allowNoArb = true;
}
CARS.odd = ODD;
if (process.env.CAR) CARS.own = profileOf(process.env.CAR);
/** Frames in each hash */
const CHUNK = 250;

type Course = [t: number, value: number][];
type Climb = { finishS: number; endS: number; startS: number };
interface Drive {
  name: string;
  car: "bonneville" | "vw-scirocco-gtx" | "odd" | "nissan-r33-jgtc" | "nissan-r32-jtcc" | "amg-gt3" | "lc-gt3" | "lc-lmdh" | "lc25" | "lc26" | "own";
  track: keyof typeof TRACKS;
  climb?: Climb;
  /** With this pit lane of tests/pit_road_reference.json, on its model's ground and between its walls */
  pits?: number;
  /** Along that lane (m): where it leaves the road, other than its own */
  leaveM?: number;
  /**
   * How a made-up driver steers there: along the lane so far right of it (m), or, before `until`, along the lap so far
   * right of it. Driven once; what it steered is kept as `inputs.steer`
   */
  follows?: { lane?: Course; lap?: Course; until?: number };
  /** The speed limiter (km/h, 0 when off): the last point's value */
  limiter?: Course;
  seconds: number;
  /** Lengths of the frames (s), over and over */
  frames: number[];
  autopilot?: Course;
  pace?: number;
  /** Without `slide`, its dial stays where the car has it */
  aids?: { traction: number; tractionCut: number; abs: number; slide?: number };
  /** On the Pro preset, with its aids */
  pro?: boolean;
  /** The file has what the autopilot learnt of each corner */
  learns?: boolean;
  manual?: boolean;
  /** With `manual`: the clutch by the pedal */
  clutchPedal?: boolean;
  noClutch?: boolean;
  wheel?: boolean;
  restsInNeutral?: boolean;
  burnsFuel?: boolean;
  engineMap?: number;
  warm?: boolean;
  blankets?: boolean;
  /** The circuit's weather goes on around it (TrackEnvironment) */
  weather?: { weather: WeatherPresetId; timeOfDay: TimeOfDayId; timeScale: number; seed: number };
  water?: number;
  wetness?: number;
  /** `keys` (−1, 0, 1) and `stick` steer through the steering assist; `steer` is then given only when it is here */
  inputs?: Partial<Record<"throttle" | "brake" | "clutch" | "steer" | "keys" | "stick" | "handbrake" | "push", Course>>;
  /** The stick through the assist (default), or straight to the rack */
  stickAssist?: boolean;
  /** The assist's sliders for the stick and the keys, where not the defaults */
  assist?: { stick?: Partial<DeviceAssistTuning & { steeringRate: number }>; keys?: Partial<DeviceAssistTuning & { steerRiseS: number; steerReturnS: number }> };
  shifts?: [t: number, what: "up" | "down" | "neutral" | "first" | "reverse"][];
  /** When the driver presses the flaps' button */
  flaps?: number[];
  /** What race control says from a time on: a race is on, the car ahead is near enough, and nothing may be used */
  control?: [t: number, racing: boolean, near: boolean, shut: boolean][];
  /** When the driver presses the overtake mode's button */
  overtake?: number[];
  /** The overtake mode never comes on by itself */
  noneByItself?: boolean;
  againstTime?: boolean;
  /** What a computer driver does with its battery */
  battery?: [t: number, use: "attack" | "balanced" | "conserve" | null][];
  skill?: number;
  /** On the grid again, or elsewhere on the circuit, or something done to the car */
  events?: ({ at: number } & (
    | { grid: number; race: boolean }
    | { s: number; speed: number; lateral: number; keepTyres: boolean }
    | { fuel: number }
    /** Put in this pit box, or at the back of the grid, on the tyres it has */
    | { box: number }
    | { back: true }
    | { lift: number; spin: [number, number, number] }
    | { broken: true }
    /** The button that boosts for some seconds */
    | { boost: true }
    | { setup: { tyres?: TyreSetup; chassis?: Partial<ChassisSetup>; tuner?: LiveTunerPatch; aero?: "low_downforce" | "balanced" | "high_downforce"; compound?: "soft" | "medium" | "hard" | "intermediate" | "wet" } }
  ))[];
}

// ---- The drives

const EVEN = [1 / 60];
const UNEVEN = [0.0166, 0.0171, 0.0031, 0.0009, 0.0333, 0.0166, 0.31, 0.0004, 0.0118];
const STEPS = [0.002];
/** The rim's degrees for a steer of 1 in drives with a wheel: 5 % past the lock of 900 degrees, into the soft lock */
const RIM_PER_STEER = 472.5;
const RIM_LOCK = 900;
/** The force's settings, a drive's by its place in the list: the G29's defaults, then all on, then turned round */
const FORCE_SETTINGS: FfbShapeSettings[] = [
  { ffbGain: 1, ffbMinForce: 0.05, ffbCurve: 1, ffbFilterS: 0, ffbInvert: false, ffbCollisionGuard: true, ffbDownforceComp: 0, ffbDamping: 0.1, ffbKerb: 0.35, ffbAbs: 0.2, ffbSlip: 1, ffbShift: 0 },
  { ffbGain: 1.7, ffbMinForce: 0.12, ffbCurve: 0.7, ffbFilterS: 0.012, ffbInvert: false, ffbCollisionGuard: true, ffbDownforceComp: 0.8, ffbDamping: 0.4, ffbKerb: 1, ffbAbs: 1, ffbSlip: 0.6, ffbShift: 0.8 },
  { ffbGain: 0.6, ffbMinForce: 0, ffbCurve: 1.6, ffbFilterS: 0.03, ffbInvert: true, ffbCollisionGuard: false, ffbDownforceComp: 0.3, ffbDamping: 0, ffbKerb: 0.5, ffbAbs: 0, ffbSlip: 0, ffbShift: 1 },
];
/** The rev lights of the Scirocco and the cars made from it: a mod's are its base car's, as its steering wheel's lock is */
const SHIFT_CAR = "vw-scirocco-gtx";
const R33 = "nissan-r33-jgtc";
const R32 = "nissan-r32-jtcc";
const AMG = "amg-gt3";
const LC = "lc-gt3";
const LMDH = "lc-lmdh";
const F1 = "lc25";
const F26 = "lc26";
const steady = (value: number): Course => [[0, value]];

const DRIVES: Drive[] = [
  { name: "the autopilot's lap in the Scirocco", car: "vw-scirocco-gtx", track: "pad", seconds: 100, frames: EVEN, autopilot: steady(1) },
  { name: "the Scirocco over hills", car: "vw-scirocco-gtx", track: "hilly", seconds: 190, frames: UNEVEN, autopilot: steady(1) },
  { name: "the Bonneville over hills", car: "bonneville", track: "hilly", seconds: 70, frames: EVEN, autopilot: steady(1), pace: 0.95 },
  { name: "flat out", car: "vw-scirocco-gtx", track: "pad", seconds: 100, frames: STEPS, autopilot: steady(1), pace: 1.12 },
  { name: "flat out on the Bonneville", car: "bonneville", track: "pad", seconds: 100, frames: UNEVEN, autopilot: steady(1), pace: 1.15 },
  { name: "flat out over hills", car: "vw-scirocco-gtx", track: "hilly", seconds: 90, frames: EVEN, autopilot: steady(1), pace: 1.1 },
  { name: "the autopilot in rain", car: "vw-scirocco-gtx", track: "pad", seconds: 70, frames: EVEN, autopilot: steady(1), water: 0.6, wetness: 0.9, pace: 1 },
  { name: "the autopilot on a damp road", car: "vw-scirocco-gtx", track: "hilly", seconds: 70, frames: EVEN, autopilot: steady(1), water: 0.1, wetness: 0.4, pace: 1 },
  { name: "the autopilot as it starts to rain", car: "bonneville", track: "pad", seconds: 60, frames: EVEN, autopilot: steady(1), wetness: 0.17, pace: 1 },
  { name: "the Bonneville in a downpour", car: "bonneville", track: "pad", seconds: 90, frames: EVEN, autopilot: steady(1), water: 2.5, wetness: 1, pace: 1 },
  { name: "the autopilot takes over and lets go", car: "bonneville", track: "pad", seconds: 60, frames: UNEVEN, autopilot: [[0, 1], [12, 0], [12.5, 1], [22, 0], [25, 1], [40, 0], [44, 1]], inputs: { throttle: steady(0.5), steer: [[12, 0], [25, 0.1], [40, -0.1]] } },
  { name: "the autopilot standing still", car: "vw-scirocco-gtx", track: "hilly", seconds: 14, frames: EVEN, autopilot: steady(1), pace: 0 },
  { name: "the autopilot put off the road", car: "vw-scirocco-gtx", track: "pad", seconds: 50, frames: EVEN, autopilot: steady(1), events: [{ at: 1, s: 300, speed: 20, lateral: 9, keepTyres: true }, { at: 14, s: 900, speed: 0, lateral: -14, keepTyres: false }, { at: 28, s: 1500, speed: 45, lateral: 3, keepTyres: true }] },
  { name: "grid places", car: "bonneville", track: "pad", seconds: 16, frames: EVEN, autopilot: [[0, 0], [6, 1]], inputs: { throttle: steady(0.8) }, events: [{ at: 2, grid: 3, race: true }, { at: 5, grid: 19, race: false }, { at: 8, grid: 40, race: true }, { at: 12, grid: 1, race: false }] },
  { name: "grid places without a grid", car: "vw-scirocco-gtx", track: "hilly", seconds: 9, frames: EVEN, restsInNeutral: true, inputs: { throttle: steady(0.6) }, events: [{ at: 2, grid: 3, race: false }, { at: 5, grid: 12, race: true }] },
  { name: "a hill climb", car: "vw-scirocco-gtx", track: "hilly", climb: { finishS: 2100, endS: 2500, startS: 6000 }, seconds: 130, frames: EVEN, autopilot: steady(1), pace: 1 },
  { name: "a hill climb from a rolling start", car: "bonneville", track: "hilly", climb: { finishS: 900, endS: 1500, startS: 5900 }, seconds: 60, frames: EVEN, autopilot: steady(1), events: [{ at: 0.5, s: 6200, speed: 30, lateral: 0, keepTyres: true }, { at: 45, s: 6500, speed: 2, lateral: 0, keepTyres: true }] },
  { name: "fuel runs out", car: "vw-scirocco-gtx", track: "pad", seconds: 30, frames: EVEN, autopilot: steady(1), burnsFuel: true, events: [{ at: 8, fuel: 0.01 }, { at: 22, fuel: 9 }] },
  { name: "each engine map burns less", car: "vw-scirocco-gtx", track: "pad", seconds: 12, frames: UNEVEN, burnsFuel: true, engineMap: 4, inputs: { throttle: [[0, 0], [4, 1], [8, 1], [8.1, 0.005]] } },
  { name: "the weakest engine map", car: "bonneville", track: "pad", seconds: 6, frames: EVEN, burnsFuel: true, engineMap: 5, inputs: { throttle: steady(1) } },
  { name: "fallen through the ground", car: "bonneville", track: "pad", seconds: 12, frames: EVEN, inputs: { throttle: steady(0.7) }, events: [{ at: 4, lift: -40, spin: [0, 0, 0] }, { at: 8, broken: true }] },
  { name: "wheels in the air beside the road", car: "vw-scirocco-gtx", track: "pad", seconds: 16, frames: STEPS, events: [
    { at: 0.5, s: 250, speed: 10, lateral: 7.2, keepTyres: true }, { at: 1, lift: 0.1, spin: [0, 0, 2.2] }, { at: 3, s: 250, speed: 10, lateral: 7.9, keepTyres: true }, { at: 3.5, lift: 0.1, spin: [0, 0, -2.2] },
    { at: 6, s: 250, speed: 15, lateral: -7.2, keepTyres: true }, { at: 6.5, lift: 0.1, spin: [0, 0, 2] }, { at: 9, s: 250, speed: 15, lateral: -8, keepTyres: true }, { at: 9.4, lift: 0.1, spin: [1, 0, -2] }, { at: 12, lift: 2, spin: [0.2, 0, 0.1] }] },
  { name: "along the edge", car: "bonneville", track: "pad", seconds: 24, frames: STEPS, wheel: true, inputs: { throttle: steady(0.25), steer: [[0, 0], [3, 0.02], [8, -0.02], [14, 0.02], [20, -0.01]] }, events: [{ at: 0.2, s: 200, speed: 12, lateral: 7, keepTyres: true }, { at: 12, s: 200, speed: 12, lateral: -7, keepTyres: true }] },
  { name: "by hand with all gears", car: "bonneville", track: "pad", seconds: 22, frames: EVEN, manual: true, clutchPedal: true, restsInNeutral: true, inputs: { throttle: [[0, 0], [1, 0.4], [2, 1]], clutch: [[0, 1], [1.2, 1], [2.4, 0], [5.9, 0], [6, 1], [6.3, 0]] }, shifts: [[0.6, "up"], [6, "up"], [10, "up"], [14, "down"], [16, "neutral"], [17, "first"]] },
  { name: "reverse", car: "vw-scirocco-gtx", track: "pad", seconds: 10, frames: EVEN, inputs: { throttle: [[0, 0], [1, 0.5], [5, 0.5], [5.1, 0], [7, 0], [7.1, 0.6]], brake: [[5, 0], [5.1, 1], [6.8, 1], [7, 0]], steer: [[2, 0], [3, 0.4]] }, shifts: [[0.5, "reverse"], [6.5, "first"]] },
  { name: "without a clutch pedal", car: "bonneville", track: "pad", seconds: 8, frames: EVEN, manual: true, clutchPedal: true, noClutch: true, inputs: { throttle: [[0, 0], [1, 0.8]] }, shifts: [[4, "up"]] },
  { name: "a wheel in uneven frames", car: "vw-scirocco-gtx", track: "pad", seconds: 12, frames: UNEVEN, wheel: true, inputs: { throttle: steady(0.6), steer: [[2, 0], [2.3, 0.5], [3, -0.6], [3.2, 0.2], [6, 0.1], [6.1, -1.3], [7, 0]] } },
  { name: "quick hands", car: "vw-scirocco-gtx", track: "pad", seconds: 12, frames: UNEVEN, inputs: { throttle: steady(0.6), steer: [[2, 0], [2.01, 1], [3, 1], [3.01, -1], [5, -1], [5.01, 0.1]] } },
];
for (const abs of [1, 3, 7, 12])
  DRIVES.push({ name: `full brakes with ABS ${abs}`, car: abs % 2 ? "vw-scirocco-gtx" : "bonneville", track: "pad", seconds: 6, frames: EVEN, aids: { traction: 0, tractionCut: 1, abs }, inputs: { brake: [[0.5, 0], [0.6, 1]], steer: [[1.5, 0], [2.5, 0.3]] }, events: [{ at: 0.1, s: 60, speed: 42, lateral: 0, keepTyres: false }] });
for (const traction of [1, 2, 4, 8, 12])
  DRIVES.push({ name: `full throttle with traction ${traction}`, car: traction % 2 ? "bonneville" : "vw-scirocco-gtx", track: "pad", seconds: 10, frames: EVEN, aids: { traction, tractionCut: 1 + ((traction * 5) % 12), abs: 0 }, inputs: { throttle: [[0.5, 0], [0.6, 1]], steer: [[2, 0], [3, 0.5], [6, -0.7]] } });
for (const [i, water] of [0.05, 0.3, 1.2].entries())
  for (const traction of [1, 2, 6])
    DRIVES.push({ name: `traction ${traction} in ${water} mm of water`, car: i === 1 ? "bonneville" : "vw-scirocco-gtx", track: "pad", seconds: 10, frames: EVEN, water, wetness: [0.2, 0.7, 1][i], aids: { traction, tractionCut: 6, abs: 5 }, inputs: { throttle: [[0.5, 0], [0.6, 1], [7, 1], [7.1, 0]], brake: [[7, 0], [7.2, 1]], steer: [[2, 0], [3, 0.5], [6, -0.7]] } });

/** Chance from a fixed seed (mulberry32) */
let seed = 20261216;
function chance(): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 2 ** 32;
}
const between = (a: number, b: number) => Number((a + (b - a) * chance()).toFixed(3));
const pick = <T>(list: readonly T[]): T => list[Math.floor(chance() * list.length)];
const some = (share: number) => chance() < share;
function course(seconds: number, value: () => number): Course {
  const out: Course = [];
  for (let t = 0; t < seconds; t = Number((t + between(0.05, 4)).toFixed(3))) out.push([t, value()]);
  return out;
}
for (let i = 0; i < 48; i++) {
  const seconds = 16;
  const track = pick(["pad", "hilly"] as const);
  const wet = some(0.35);
  const autopilot = some(0.35);
  DRIVES.push({
    name: `by chance ${i + 1}`, car: pick(["bonneville", "vw-scirocco-gtx"] as const), track, seconds, frames: pick([EVEN, UNEVEN, STEPS, [0.007]]),
    ...(autopilot ? { autopilot: some(0.5) ? steady(1) : course(seconds, () => Number(some(0.6))), pace: between(0.7, 1.2) } : {}),
    aids: { traction: Math.floor(between(0, 12.99)), tractionCut: Math.floor(between(1, 12.99)), abs: Math.floor(between(0, 12.99)) },
    ...(some(0.3) ? { manual: true, clutchPedal: some(0.5) } : {}),
    wheel: some(0.5), restsInNeutral: some(0.2), burnsFuel: some(0.3), engineMap: 1 + Math.floor(between(0, 4.99)), warm: some(0.4),
    ...(wet ? { water: some(0.8) ? between(0, 2) : 0, wetness: between(0, 1) } : {}),
    inputs: {
      throttle: course(seconds, () => (some(0.4) ? 1 : between(0, 1))), brake: course(seconds, () => (some(0.6) ? 0 : between(0, 1))),
      steer: course(seconds, () => (some(0.3) ? 0 : between(-0.6, 0.6))), clutch: course(seconds, () => (some(0.85) ? 0 : 1)),
    },
    shifts: Array.from({ length: 6 }, () => [between(0.1, seconds), pick(["up", "up", "down", "neutral", "first", "reverse"] as const)]),
    events: Array.from({ length: 3 }, (_, k): NonNullable<Drive["events"]>[number] => {
      const at = Number((0.5 + k * 5 + between(0, 4)).toFixed(3));
      return some(0.15) ? { at, grid: Math.floor(between(0, 22)), race: some(0.5) } : some(0.15) ? { at, lift: between(0, 0.4), spin: [between(-1, 1), between(-1, 1), between(-2, 2)] } : { at, s: between(-500, 7000), speed: some(0.2) ? 0 : between(0, 45), lateral: some(0.5) ? between(-2, 2) : between(-12, 12), keepTyres: some(0.5) };
    }),
  });
}

DRIVES.push(
  { name: "the odd car's lap", car: "odd", track: "pad", seconds: 80, frames: EVEN, autopilot: steady(1), pace: 1 },
  { name: "the odd car over hills", car: "odd", track: "hilly", seconds: 60, frames: EVEN, autopilot: steady(1), pace: 1.1, events: [{ at: 20, s: 1500, speed: 90, lateral: 1, keepTyres: true }, { at: 35, s: 3500, speed: 75, lateral: 0, keepTyres: true }] },
  { name: "the odd car in rain", car: "odd", track: "pad", seconds: 30, frames: EVEN, autopilot: steady(1), pace: 1, water: 0.8, wetness: 0.65 },
  { name: "a cold start", car: "odd", track: "pad", seconds: 3, frames: EVEN, blankets: false, inputs: { throttle: steady(0.5) } },
  { name: "a warm start", car: "odd", track: "pad", seconds: 3, frames: EVEN, blankets: false, warm: true, inputs: { throttle: steady(0.5) } },
  { name: "cold on the grid, warm for the race", car: "odd", track: "pad", seconds: 3, frames: EVEN, blankets: false, inputs: { throttle: steady(0.5) }, events: [{ at: 1, grid: 2, race: true }] },
  { name: "the autopilot starts warm", car: "odd", track: "pad", seconds: 3, frames: EVEN, blankets: false, autopilot: steady(1) },
  { name: "a hill climb starts warm", car: "odd", track: "hilly", climb: { finishS: 2100, endS: 2500, startS: 6000 }, seconds: 3, frames: EVEN, blankets: false, inputs: { throttle: steady(0.5) } },
);
DRIVES.push(
  { name: "a clutch pedal that the automatic gearbox ignores", car: "vw-scirocco-gtx", track: "pad", seconds: 8, frames: EVEN, clutchPedal: true, inputs: { throttle: steady(0.8), clutch: [[0, 0], [3, 0], [3.2, 1], [5, 1], [5.2, 0]] } },
  { name: "the autopilot on a road just damp", car: "odd", track: "pad", seconds: 12, frames: EVEN, autopilot: steady(1), pace: 1, wetness: 0.1507 },
  { name: "the autopilot starts in a downpour", car: "odd", track: "pad", seconds: 8, frames: EVEN, autopilot: steady(1), pace: 1, water: 1.5, wetness: 1 },
);
for (const tractionCut of [1, 4, 8, 12])
  for (const wetness of [0, 0.5, 1])
    DRIVES.push({ name: `race traction control ${tractionCut}, wetness ${wetness}`, car: "odd", track: "pad", seconds: 8, frames: EVEN, water: wetness, wetness, aids: { traction: 1 + (tractionCut % 5), tractionCut, abs: 5 }, inputs: { throttle: [[0.5, 0], [0.6, 1]], steer: [[2, 0], [3, 0.4], [6, -0.5]] } });

// Keys and a stick, through the steering assist
const WEAVE: Course = [[0, 0], [3, 0], [3.4, 1], [4.6, 1], [4.7, 0], [6, 0], [6.1, -1], [7.5, -1], [7.6, 0], [9, 0], [9.05, 1], [9.2, 1], [9.25, 0], [11, 0], [11.1, -1], [14, -1], [14.1, 0]];
const STICK_WEAVE: Course = [[0, 0], [3, 0], [3.5, 0.7], [5, 0.2], [5.3, -0.9], [7, -0.4], [7.2, 0.03], [9, 0], [9.1, 1], [10, 1], [10.4, -1], [12, 0.5], [13, 0]];
DRIVES.push(
  { name: "keys on the Scirocco", car: "vw-scirocco-gtx", track: "pad", seconds: 16, frames: UNEVEN, inputs: { throttle: [[0, 0], [0.5, 0.8], [8, 0.8], [8.2, 0.2], [10, 1]], brake: [[7, 0], [7.2, 0.6], [8, 0]], keys: WEAVE } },
  { name: "keys on the Bonneville", car: "bonneville", track: "pad", seconds: 16, frames: EVEN, inputs: { throttle: steady(1), keys: WEAVE } },
  { name: "keys at speed", car: "vw-scirocco-gtx", track: "pad", seconds: 14, frames: EVEN, inputs: { throttle: steady(1), keys: [[0, 0], [5, 0], [5.05, 1], [5.15, 0], [7, 0], [7.1, -1], [8.5, -1], [8.6, 1], [9.5, 1], [9.6, 0]] }, events: [{ at: 0.1, s: 300, speed: 55, lateral: 0, keepTyres: true }] },
  { name: "a stick on the Bonneville", car: "bonneville", track: "pad", seconds: 15, frames: UNEVEN, inputs: { throttle: [[0, 0.3], [2, 1]], brake: [[8, 0], [8.3, 0.9], [9.5, 0]], stick: STICK_WEAVE } },
  { name: "a stick on the Scirocco at speed", car: "vw-scirocco-gtx", track: "pad", seconds: 14, frames: EVEN, inputs: { throttle: steady(0.9), stick: STICK_WEAVE }, events: [{ at: 0.1, s: 800, speed: 50, lateral: 0, keepTyres: true }] },
  { name: "a stick straight to the rack", car: "vw-scirocco-gtx", track: "pad", seconds: 12, frames: UNEVEN, stickAssist: false, inputs: { throttle: steady(0.7), stick: STICK_WEAVE } },
  { name: "keys hand over to the stick and a wheel", car: "vw-scirocco-gtx", track: "pad", seconds: 16, frames: EVEN, inputs: { throttle: steady(0.7), keys: [[0, 0], [2, 0], [2.1, 1], [3, 1], [3.05, 0], [8, 0], [8.1, -1], [9, -1], [9.05, 0]], stick: [[0, 0], [3.1, 0], [3.2, 0.04], [3.5, 0.04], [3.6, 0.5], [5, 0.5], [5.1, 0], [10, 0]], steer: [[0, 0], [11, 0], [11.5, 0.3], [13, -0.2]] } },
  { name: "keys hand over to a wheel", car: "bonneville", track: "pad", seconds: 10, frames: STEPS, wheel: true, inputs: { throttle: steady(0.6), keys: [[0, 0], [2, 0], [2.1, -1], [3, -1], [3.05, 0]], steer: [[0, 0], [3, 0.4], [6, -0.3]] } },
  { name: "the autopilot takes the keys", car: "vw-scirocco-gtx", track: "pad", seconds: 14, frames: EVEN, autopilot: [[0, 0], [4, 1], [7, 0]], inputs: { throttle: steady(0.8), keys: [[0, 0], [2, 0], [2.1, 1], [10, 1], [10.1, 0]] } },
  { name: "keys as the car is put elsewhere", car: "vw-scirocco-gtx", track: "pad", seconds: 10, frames: EVEN, inputs: { throttle: steady(0.8), keys: [[0, 0], [2, 0], [2.1, -1], [8, -1], [8.1, 0]] }, events: [{ at: 4, s: 1200, speed: 30, lateral: 1, keepTyres: true }] },
  { name: "keys through a slide", car: "odd", track: "pad", seconds: 14, frames: EVEN, aids: { traction: 0, tractionCut: 1, abs: 0 }, water: 0.4, wetness: 0.8, inputs: { throttle: [[0, 1], [6, 1], [6.1, 0.4], [9, 1]], keys: [[0, 0], [3, 0], [3.1, 1], [7, 1], [7.1, -1], [9, -1], [9.1, 1], [11, 1], [11.1, 0]] }, events: [{ at: 0.1, s: 500, speed: 30, lateral: 0, keepTyres: true }] },
  { name: "a stick through a slide", car: "odd", track: "pad", seconds: 14, frames: UNEVEN, aids: { traction: 0, tractionCut: 1, abs: 0 }, water: 0.4, wetness: 0.8, inputs: { throttle: steady(1), stick: [[0, 0], [3, 0], [3.3, 1], [7, 1], [7.3, -1], [9, -0.6], [9.3, 1], [11, 0]] }, events: [{ at: 0.1, s: 500, speed: 30, lateral: 0, keepTyres: true }] },
  { name: "a stick in reverse", car: "vw-scirocco-gtx", track: "pad", seconds: 10, frames: EVEN, inputs: { throttle: [[0, 0], [1, 0.5]], stick: [[0, 0], [3, 0.8], [6, -0.8]] }, shifts: [[0.5, "reverse"]] },
  { name: "keys off the road and over hills", car: "vw-scirocco-gtx", track: "hilly", seconds: 20, frames: EVEN, inputs: { throttle: steady(1), keys: WEAVE }, events: [{ at: 0.1, s: 1500, speed: 40, lateral: 9, keepTyres: true }, { at: 14, s: 3500, speed: 40, lateral: 0, keepTyres: true }] },
  { name: "keys with a quick ramp", car: "bonneville", track: "pad", seconds: 16, frames: UNEVEN, assist: { keys: { steerRiseS: 0.08, steerReturnS: 0.3, selfSteerStrength: 0.85, dampingStrength: 0.9, speedSensitivity: 0.65, slipLimitMargin: -0.04, maxSelfSteerAngleDeg: 30 } }, inputs: { throttle: steady(0.9), keys: WEAVE } },
  { name: "keys with a slow ramp", car: "vw-scirocco-gtx", track: "pad", seconds: 16, frames: EVEN, assist: { keys: { steerRiseS: 0.6, steerReturnS: 0.05, selfSteerStrength: 0.3, dampingStrength: 0.3, speedSensitivity: 0.25, slipLimitMargin: 0.05, maxSelfSteerAngleDeg: 8 } }, inputs: { throttle: steady(0.9), keys: WEAVE } },
  { name: "a loose stick", car: "vw-scirocco-gtx", track: "pad", seconds: 14, frames: EVEN, assist: { stick: { steeringRate: 0.75, selfSteerStrength: 0, dampingStrength: 1, speedSensitivity: 0, slipLimitMargin: 0.25, maxSelfSteerAngleDeg: 5 } }, inputs: { throttle: steady(1), stick: STICK_WEAVE } },
  { name: "a calm stick", car: "bonneville", track: "pad", seconds: 14, frames: UNEVEN, assist: { stick: { steeringRate: 0.35, selfSteerStrength: 1, dampingStrength: 0, speedSensitivity: 1, slipLimitMargin: -0.25, maxSelfSteerAngleDeg: 30 } }, inputs: { throttle: steady(1), stick: STICK_WEAVE } },
  { name: "a wheel to the lock and back", car: "vw-scirocco-gtx", track: "pad", seconds: 14, frames: STEPS, wheel: true, aids: { traction: 4, tractionCut: 4, abs: 4 }, inputs: { throttle: [[0, 0.3], [1, 1], [6, 1], [6.1, 0], [9, 0.8]], brake: [[6, 0], [6.1, 1], [8, 1], [8.1, 0]], steer: [[0, 0], [2, 0], [2.6, 1.08], [3.6, 1.08], [4.2, -1.1], [5, -0.2], [7, 0.4], [10, -0.6], [12, 0]] }, events: [{ at: 0.1, s: 400, speed: 35, lateral: 0, keepTyres: true }] },
  { name: "a wheel off the road and over hills", car: "bonneville", track: "hilly", seconds: 16, frames: STEPS, wheel: true, inputs: { throttle: steady(0.9), brake: [[9, 0], [9.2, 0.8], [10, 0]], steer: [[0, 0], [3, 0.5], [5, -0.6], [8, 0.9], [11, -0.9], [14, 0.2]] }, shifts: [[4, "up"], [7, "up"], [12, "down"]], events: [{ at: 0.1, s: 1500, speed: 38, lateral: 9, keepTyres: true }, { at: 8, s: 3500, speed: 45, lateral: -6, keepTyres: true }] },
  { name: "a wheel turned at a standstill", car: "bonneville", track: "pad", seconds: 12, frames: STEPS, wheel: true, inputs: { throttle: steady(0), steer: [[0, 0], [2, 0], [2.3, 1.1], [5, 1.1], [5.3, 0], [7, 0], [7.3, -1.1], [9, -1.1], [9.3, 0]] } },
  { name: "a wheel on the odd car through a slide", car: "odd", track: "pad", seconds: 12, frames: STEPS, wheel: true, aids: { traction: 0, tractionCut: 1, abs: 0 }, water: 0.4, wetness: 0.8, inputs: { throttle: [[0, 1], [6, 1], [6.1, 0.3], [8, 1]], brake: [[9, 0], [9.1, 1], [10, 0]], steer: [[0, 0], [3, 0], [3.4, 0.7], [6, -0.8], [8, 0.3], [11, 0]] }, events: [{ at: 0.1, s: 500, speed: 45, lateral: 0, keepTyres: true }] },
  { name: "sliders out of their range", car: "vw-scirocco-gtx", track: "pad", seconds: 10, frames: EVEN, assist: { stick: { steeringRate: 0.5, selfSteerStrength: 7, dampingStrength: -2, speedSensitivity: NaN, slipLimitMargin: 1, maxSelfSteerAngleDeg: 90 }, keys: { steerRiseS: 0, steerReturnS: -1, selfSteerStrength: NaN, maxSelfSteerAngleDeg: 1 } }, inputs: { throttle: steady(1), stick: [[0, 0], [4, 0.6], [7, -0.6]], keys: [[0, 0], [8, 0], [8.1, 1]] } },
);
for (let i = 0; i < 24; i++) {
  const seconds = 16;
  const keys = some(0.5);
  const stick = !keys || some(0.3);
  const level = () => (some(0.4) ? 0 : some(0.5) ? 1 : -1);
  const tuning = () => ({ selfSteerStrength: between(0, 1), dampingStrength: between(0, 1), speedSensitivity: between(0, 1), slipLimitMargin: between(-0.25, 0.25), maxSelfSteerAngleDeg: between(5, 30) });
  DRIVES.push({
    name: `steered by chance ${i + 1}`, car: pick(["bonneville", "vw-scirocco-gtx", "odd"] as const), track: pick(["pad", "hilly"] as const), seconds, frames: pick([EVEN, UNEVEN, STEPS, [0.007]]),
    aids: { traction: Math.floor(between(0, 12.99)), tractionCut: Math.floor(between(1, 12.99)), abs: Math.floor(between(0, 12.99)) },
    stickAssist: some(0.85), wheel: some(0.3),
    ...(some(0.3) ? { water: between(0, 1.5), wetness: between(0, 1) } : {}),
    ...(some(0.6) ? { assist: { stick: { ...tuning(), steeringRate: between(0.35, 0.75) }, keys: { ...tuning(), steerRiseS: between(0.05, 0.6), steerReturnS: between(0.05, 0.4) } } } : {}),
    ...(some(0.2) ? { autopilot: course(seconds, () => Number(some(0.3))), pace: between(0.7, 1.1) } : {}),
    inputs: {
      throttle: course(seconds, () => (some(0.4) ? 1 : between(0, 1))), brake: course(seconds, () => (some(0.7) ? 0 : between(0, 1))),
      ...(keys ? { keys: course(seconds, level) } : {}),
      ...(stick ? { stick: course(seconds, () => (some(0.3) ? 0 : between(-1, 1))) } : {}),
      ...(some(0.2) ? { steer: course(seconds, () => between(-0.5, 0.5)) } : {}),
    },
    shifts: Array.from({ length: 2 }, () => [between(0.1, seconds), pick(["up", "down", "first", "reverse"] as const)]),
    events: [{ at: between(0.05, 0.3), s: between(0, 6000), speed: between(0, 50), lateral: some(0.7) ? between(-2, 2) : between(-12, 12), keepTyres: some(0.5) }, { at: between(6, 12), s: between(0, 6000), speed: between(0, 50), lateral: between(-4, 4), keepTyres: some(0.5) }],
  });
}

// The engineer's garage: setups put on before the start and while driving
/** Some of the offsets, mostly in their ranges, some at or past their ends and between their steps */
function someChassis(share = 0.5): Partial<ChassisSetup> {
  const out: Partial<ChassisSetup> = {};
  for (const [key, r] of Object.entries(CHASSIS_LIMITS) as [keyof ChassisSetup, (typeof CHASSIS_LIMITS)[keyof ChassisSetup]][]) {
    if (!some(share)) continue;
    out[key] = some(0.15) ? pick([r.min, r.max]) : some(0.1) ? between(r.min * 1.5 - 1, r.max * 1.5 + 1) : between(r.min, r.max);
  }
  if (some(0.15)) out.arbFrontPct = -100;
  if (some(0.15)) out.arbRearPct = -100;
  return out;
}
function someTyres(): TyreSetup {
  const psi = () => (some(0.1) ? between(5, 60) : between(18, 40));
  return { coldPressurePsi: { fl: psi(), fr: psi(), rl: psi(), rr: psi() }, camberDeg: { front: between(-3.6, 0.4), rear: between(-2.6, 0.4) } };
}
DRIVES.push(
  { name: "a garage setup on the Scirocco's lap", car: "vw-scirocco-gtx", track: "pad", seconds: 60, frames: EVEN, autopilot: steady(1), pace: 1, events: [{ at: 0, setup: { tyres: someTyres(), chassis: someChassis(0.8) } }] },
  { name: "a garage setup over hills", car: "bonneville", track: "hilly", seconds: 40, frames: UNEVEN, autopilot: steady(1), pace: 1, events: [{ at: 0, setup: { tyres: someTyres(), chassis: someChassis(0.8) } }] },
  { name: "the odd car with its bars off", car: "odd", track: "pad", seconds: 30, frames: EVEN, autopilot: steady(1), pace: 1, events: [{ at: 0, setup: { tyres: someTyres(), chassis: { arbFrontPct: -100, arbRearPct: -100, springRearPct: 20 } } }] },
  { name: "setups changed while driving", car: "vw-scirocco-gtx", track: "pad", seconds: 30, frames: EVEN, burnsFuel: true, inputs: { throttle: steady(0.9), keys: WEAVE }, events: [
    { at: 0, setup: { chassis: { fuelDeltaKg: 10, springFrontPct: 15 } } }, { at: 8, setup: { chassis: { fuelDeltaKg: 10, springFrontPct: -30, rideHeightFrontMm: 12, rideHeightRearMm: -9 } } },
    { at: 14, setup: { tyres: someTyres() } }, { at: 18, grid: 2, race: false }, { at: 24, setup: { chassis: { fuelDeltaKg: -10, brakePowerPct: -20 } } }] },
  { name: "blankets from the garage", car: "odd", track: "pad", seconds: 6, frames: EVEN, inputs: { throttle: steady(0.5) }, events: [{ at: 0, setup: { chassis: { tyreBlankets: 1 } } }, { at: 0.5, grid: 1, race: false }, { at: 3, setup: { chassis: { tyreBlankets: -1 } } }, { at: 3.5, grid: 1, race: false }] },
  { name: "no blankets from the garage", car: "vw-scirocco-gtx", track: "pad", seconds: 3, frames: EVEN, inputs: { throttle: steady(0.5) }, events: [{ at: 0, setup: { chassis: { tyreBlankets: -1 } } }, { at: 0.5, grid: 1, race: false }] },
  { name: "a quick steering ratio on keys", car: "vw-scirocco-gtx", track: "pad", seconds: 14, frames: EVEN, inputs: { throttle: steady(1), keys: WEAVE }, events: [{ at: 0, setup: { chassis: { steerRatioDelta: -2.6 } } }] },
  { name: "a slow steering ratio for the autopilot", car: "bonneville", track: "pad", seconds: 30, frames: EVEN, autopilot: steady(1), pace: 1, events: [{ at: 0, setup: { chassis: { steerRatioDelta: 3.4 } } }] },
  // The electronics' dials, turned before the start and between two stops: the brakes' share and migration, the aids
  { name: "the electronics dialled between stops", car: "vw-scirocco-gtx", track: "pad", seconds: 20, frames: EVEN, inputs: { throttle: [[0, 0], [0.5, 1], [6, 1], [6.1, 0], [11, 0], [11.1, 1], [16, 1], [16.1, 0]], brake: [[6, 0], [6.2, 1], [8.5, 1], [8.6, 0], [16, 0], [16.2, 0.8], [19, 0.8], [19.1, 0]], keys: WEAVE }, events: [
    { at: 0, setup: { tuner: { brakeBiasPct: 61.5, brakeMigrationPct: 4, tcLevel: 2, tc2Level: 9, absLevel: 9, engineMap: 4 } } },
    { at: 10, setup: { tuner: { brakeBiasPct: 52, brakeMigrationPct: 0, tcLevel: 0, absLevel: 0, engineMap: 1 } } }] },
  { name: "a quick steering ratio on a stick", car: "odd", track: "pad", seconds: 14, frames: UNEVEN, inputs: { throttle: steady(0.9), stick: STICK_WEAVE }, events: [{ at: 0, setup: { chassis: { steerRatioDelta: -1.7 } } }] },
);
for (let i = 0; i < 12; i++) {
  const seconds = 20;
  const autopilot = some(0.5);
  DRIVES.push({
    name: `set up by chance ${i + 1}`, car: pick(["bonneville", "vw-scirocco-gtx", "odd"] as const), track: pick(["pad", "hilly"] as const), seconds, frames: pick([EVEN, UNEVEN, [0.007]]),
    burnsFuel: some(0.5), warm: some(0.5),
    ...(autopilot ? { autopilot: steady(1), pace: between(0.8, 1.1) } : { inputs: { throttle: course(seconds, () => (some(0.4) ? 1 : between(0, 1))), brake: course(seconds, () => (some(0.7) ? 0 : between(0, 1))), steer: course(seconds, () => (some(0.3) ? 0 : between(-0.5, 0.5))) } }),
    events: [
      { at: 0, setup: { tyres: someTyres(), chassis: someChassis() } },
      { at: between(4, 9), setup: some(0.5) ? { chassis: someChassis(0.3) } : { tyres: someTyres() } },
      some(0.5) ? { at: between(10, 14), grid: Math.floor(between(0, 8)), race: some(0.3) } : { at: between(10, 14), s: between(0, 6000), speed: between(0, 40), lateral: between(-3, 3), keepTyres: some(0.5) },
      { at: between(15, 18), setup: { chassis: someChassis(0.3) } },
    ],
  });
}

// ---- Hashes, as `Hash` in tests/driven_car_test.cpp

const bits = new DataView(new ArrayBuffer(8));
class Hash {
  private a = 0x811c9dc5;
  private b = 0x1234567;
  add(y: number): void {
    bits.setFloat64(0, y);
    for (const word of Number.isNaN(y) ? [0x7ff80000, 0] : [bits.getUint32(0), bits.getUint32(4)]) {
      this.a = Math.imul(this.a ^ word, 0x01000193);
      this.a ^= this.a >>> 15;
      this.b = Math.imul(this.b ^ word, 0x5bd1e995);
      this.b ^= this.b >>> 13;
    }
  }
  get text(): string {
    return [this.a, this.b].map((x) => (x >>> 0).toString(16).padStart(8, "0")).join("");
  }
}

// On the Test Pad's made-up model (tools/pad-model.ts): its fitted road, kerbs, run-off, gravel and grass
DRIVES.push(
  { name: "keys round the pad's model", car: "vw-scirocco-gtx", track: "padModel", seconds: 45, frames: UNEVEN, inputs: { throttle: [[0, 0], [0.5, 0.8], [20, 0.8], [20.2, 0.3], [22, 1]], brake: [[19, 0], [19.2, 0.6], [20, 0]], keys: WEAVE } },
  { name: "onto the model's grass", car: "bonneville", track: "padModel", seconds: 20, frames: EVEN, inputs: { throttle: steady(0.5), steer: [[0, 0], [4, 0.05], [9, -0.05]] }, events: [{ at: 0.2, s: 300, speed: 20, lateral: 11, keepTyres: true }, { at: 10, s: 1200, speed: 25, lateral: -13, keepTyres: true }] },
  { name: "over the model's kerbs", car: "bonneville", track: "padModel", seconds: 24, frames: STEPS, wheel: true, inputs: { throttle: steady(0.3), steer: [[0, 0], [3, 0.03], [8, -0.03], [14, 0.03], [20, -0.02]] }, events: [{ at: 0.2, s: 200, speed: 14, lateral: 6.5, keepTyres: true }, { at: 12, s: 600, speed: 14, lateral: -6.5, keepTyres: true }] },
  { name: "into the model's gravel", car: "vw-scirocco-gtx", track: "padModel", seconds: 16, frames: EVEN, inputs: { throttle: steady(0.4) }, events: [{ at: 0.1, s: 800, speed: 22, lateral: 12, keepTyres: true }, { at: 8, s: 1600, speed: 22, lateral: -12, keepTyres: true }] },
  { name: "grid places on the model", car: "vw-scirocco-gtx", track: "padModel", seconds: 10, frames: EVEN, inputs: { throttle: steady(0.7) }, events: [{ at: 2, grid: 3, race: true }, { at: 6, grid: 12, race: false }] },
  { name: "the autopilot where the model's road is short", car: "vw-scirocco-gtx", track: "padModel", seconds: 36, frames: EVEN, autopilot: steady(1), pace: 1, events: [{ at: 0.1, s: 930, speed: 25, lateral: -4, keepTyres: true }, { at: 15, s: 1010, speed: 15, lateral: -5, keepTyres: true }, { at: 26, s: 1440, speed: 20, lateral: 3, keepTyres: true }] },
  { name: "the autopilot on the pad's model", car: "vw-scirocco-gtx", track: "padModel", seconds: 60, frames: EVEN, autopilot: steady(1), pace: 1 },
  // Into the pad's model's walls (pad-model.ts): its right collider 15 m out from 80 to 620 m, its left 13.5 m out from
  // 1640 to 1780 m, its drawn rail 11.5 m right from 1000 to 1300 m and the rail's other piece 11 m left from 300 to 500 m
  { name: "into the model's right wall", car: "bonneville", track: "padModel", seconds: 14, frames: EVEN, inputs: { throttle: steady(0.6), steer: [[0, 0], [0.5, 0.12], [2.5, 0.12], [3, 0], [7, 0], [7.5, -0.12], [9.5, -0.12], [10, 0]] }, events: [{ at: 0.2, s: 150, speed: 24, lateral: 11, keepTyres: true }, { at: 7, s: 450, speed: 30, lateral: 12, keepTyres: true }] },
  { name: "along the model's drawn rail", car: "vw-scirocco-gtx", track: "padModel", seconds: 12, frames: UNEVEN, inputs: { throttle: steady(0.7), steer: [[0, 0], [0.4, 0.05], [6, 0.03], [6.5, -0.05]] }, events: [{ at: 0.1, s: 1020, speed: 26, lateral: 9, keepTyres: true }, { at: 6, s: 1180, speed: 18, lateral: 10.5, keepTyres: true }] },
  { name: "the wheel into the model's left wall", car: "bonneville", track: "padModel", seconds: 10, frames: STEPS, wheel: true, inputs: { throttle: steady(0.5), steer: [[0, 0], [0.5, -0.15], [2, -0.15], [2.5, 0.1], [5, 0.15], [6, -0.2]] }, events: [{ at: 0.1, s: 1650, speed: 20, lateral: -10, keepTyres: true }] },
  { name: "keys into the model's rail piece", car: "vw-scirocco-gtx", track: "padModel", seconds: 9, frames: EVEN, inputs: { throttle: steady(0.6), keys: [[0, 0], [0.5, -1], [1.6, -1], [1.7, 0], [4, 0], [4.1, 1], [5, 1], [5.1, 0]] }, events: [{ at: 0.1, s: 320, speed: 22, lateral: -7, keepTyres: true }] },
);

// The Skyline R33: a turbo, downforce by the ride heights, a plank, packages for its wings
DRIVES.push(
  { name: "the R33's lap", car: R33, track: "pad", seconds: 80, frames: EVEN, autopilot: steady(1), pace: 1 },
  { name: "the R33 over hills", car: R33, track: "hilly", seconds: 70, frames: UNEVEN, autopilot: steady(1), pace: 1.1, burnsFuel: true },
  { name: "the R33 in rain", car: R33, track: "pad", seconds: 40, frames: EVEN, autopilot: steady(1), pace: 1, water: 0.6, wetness: 0.9 },
  { name: "the R33 by hand on a wheel", car: R33, track: "pad", seconds: 20, frames: STEPS, wheel: true, manual: true, clutchPedal: true, aids: { traction: 5, tractionCut: 5, abs: 5 }, inputs: { throttle: [[0, 0], [1, 0.5], [2, 1], [11, 1], [11.1, 0], [14, 1]], clutch: [[0, 1], [1.2, 1], [2.4, 0]], brake: [[11, 0], [11.2, 1], [13.5, 1], [13.6, 0]], steer: [[0, 0], [5, 0], [6, 0.12], [8, -0.12], [10, 0], [15, 0.3], [18, -0.2]] }, shifts: [[0.6, "up"], [5, "up"], [8, "up"], [12, "down"], [12.6, "down"]] },
  { name: "the R33 on keys", car: R33, track: "pad", seconds: 16, frames: UNEVEN, inputs: { throttle: steady(1), keys: WEAVE } },
  { name: "the R33 slides on a dry road", car: R33, track: "pad", seconds: 12, frames: STEPS, wheel: true, aids: { traction: 3, tractionCut: 4, abs: 4 }, inputs: { throttle: steady(1), steer: [[0, 0], [2, 0.4], [5, -0.5], [8, 0.6]] }, events: [{ at: 0.1, s: 300, speed: 25, lateral: 0, keepTyres: true }] },
  { name: "the R33 with little downforce", car: R33, track: "pad", seconds: 40, frames: EVEN, autopilot: steady(1), pace: 1.05, events: [{ at: 0, setup: { aero: "low_downforce", tyres: someTyres(), chassis: someChassis(0.6) } }] },
  { name: "the R33's wings turned while driving", car: R33, track: "pad", seconds: 30, frames: EVEN, inputs: { throttle: steady(1) }, events: [{ at: 0.1, s: 100, speed: 60, lateral: 0, keepTyres: true }, { at: 4, setup: { aero: "high_downforce" } }, { at: 9, setup: { chassis: { rearWingClicks: -3 } } }, { at: 14, s: 100, speed: 60, lateral: 0, keepTyres: true }, { at: 18, setup: { aero: "low_downforce" } }] },
);
for (const traction of [1, 4, 9])
  DRIVES.push({ name: `the R33 with traction ${traction}`, car: R33, track: "pad", seconds: 10, frames: EVEN, aids: { traction, tractionCut: 13 - traction, abs: traction }, inputs: { throttle: [[0.5, 0], [0.6, 1], [7.5, 1], [7.6, 0]], brake: [[7.6, 0], [7.8, 1]], steer: [[2, 0], [3, 0.5], [6, -0.7]] } });
for (let i = 0; i < 12; i++) {
  const seconds = 16;
  const autopilot = some(0.3);
  DRIVES.push({
    name: `the R33 by chance ${i + 1}`, car: R33, track: pick(["pad", "hilly"] as const), seconds, frames: pick([EVEN, UNEVEN, STEPS, [0.007]]),
    aids: { traction: Math.floor(between(0, 12.99)), tractionCut: Math.floor(between(1, 12.99)), abs: Math.floor(between(0, 12.99)) },
    wheel: some(0.5), burnsFuel: some(0.4), warm: some(0.5), engineMap: 1 + Math.floor(between(0, 4.99)),
    ...(some(0.25) ? { water: between(0, 1.5), wetness: between(0, 1) } : {}),
    ...(autopilot ? { autopilot: steady(1), pace: between(0.8, 1.15) } : { inputs: { throttle: course(seconds, () => (some(0.5) ? 1 : between(0, 1))), brake: course(seconds, () => (some(0.7) ? 0 : between(0, 1))), steer: course(seconds, () => (some(0.3) ? 0 : between(-0.5, 0.5))) } }),
    shifts: Array.from({ length: 3 }, () => [between(0.1, seconds), pick(["up", "down"] as const)]),
    events: [
      { at: 0, setup: { aero: pick(["low_downforce", "balanced", "high_downforce"] as const), tyres: someTyres(), chassis: someChassis(0.4) } },
      { at: 0.2, s: between(0, 6000), speed: between(0, 65), lateral: between(-2, 2), keepTyres: some(0.5) },
      { at: between(6, 10), setup: { aero: pick(["low_downforce", "balanced", "high_downforce"] as const) } },
    ],
  });
}

DRIVES.push(
  { name: "the R33 on hard tyres", car: R33, track: "pad", seconds: 40, frames: EVEN, autopilot: steady(1), pace: 1, events: [{ at: 0, setup: { compound: "hard" } }, { at: 0.1, grid: 0, race: false }] },
  { name: "the R33 changes to wets in rain", car: R33, track: "pad", seconds: 40, frames: EVEN, autopilot: steady(1), pace: 1, water: 1.2, wetness: 1, events: [{ at: 0, setup: { compound: "medium" } }, { at: 12, setup: { compound: "wet" } }] },
  { name: "the R33 on intermediates on a dry road", car: R33, track: "hilly", seconds: 30, frames: EVEN, autopilot: steady(1), pace: 1, events: [{ at: 0, setup: { tyres: someTyres(), compound: "intermediate" } }, { at: 15, setup: { compound: "intermediate" } }] },
);
// The Skyline R32: four driven wheels
DRIVES.push(
  { name: "the R32's lap", car: R32, track: "pad", seconds: 80, frames: EVEN, autopilot: steady(1), pace: 1 },
  { name: "the R32 over hills in rain", car: R32, track: "hilly", seconds: 50, frames: UNEVEN, autopilot: steady(1), pace: 1, water: 0.6, wetness: 0.9, burnsFuel: true },
  { name: "the R32 by hand on a wheel", car: R32, track: "pad", seconds: 20, frames: STEPS, wheel: true, manual: true, clutchPedal: true, aids: { traction: 5, tractionCut: 5, abs: 5 }, inputs: { throttle: [[0, 0], [1, 0.5], [2, 1], [11, 1], [11.1, 0], [14, 1]], clutch: [[0, 1], [1.2, 1], [2.4, 0]], brake: [[11, 0], [11.2, 1], [13.5, 1], [13.6, 0]], steer: [[0, 0], [5, 0], [6, 0.12], [8, -0.12], [10, 0], [15, 0.3], [18, -0.2]] }, shifts: [[0.6, "up"], [5, "up"], [8, "up"], [12, "down"], [12.6, "down"]] },
  { name: "the R32 on keys", car: R32, track: "pad", seconds: 16, frames: UNEVEN, inputs: { throttle: steady(1), keys: WEAVE } },
  { name: "the R32 on wets", car: R32, track: "pad", seconds: 30, frames: EVEN, autopilot: steady(1), pace: 1, water: 1.2, wetness: 1, events: [{ at: 0, setup: { compound: "wet", tyres: someTyres(), chassis: someChassis(0.6) } }] },
);
for (const traction of [1, 5, 10])
  DRIVES.push({ name: `the R32 with traction ${traction}`, car: R32, track: "pad", seconds: 10, frames: EVEN, aids: { traction, tractionCut: 13 - traction, abs: traction }, ...(traction === 5 ? { water: 1, wetness: 0.8 } : {}), inputs: { throttle: [[0.5, 0], [0.6, 1], [7.5, 1], [7.6, 0]], brake: [[7.6, 0], [7.8, 1]], steer: [[0, 0.6], [2, 0], [3, 0.7], [6, -0.8]] } });
for (let i = 0; i < 8; i++) {
  const seconds = 16;
  DRIVES.push({
    name: `the R32 by chance ${i + 1}`, car: R32, track: pick(["pad", "hilly"] as const), seconds, frames: pick([EVEN, UNEVEN, STEPS, [0.007]]),
    aids: { traction: Math.floor(between(0, 12.99)), tractionCut: Math.floor(between(1, 12.99)), abs: Math.floor(between(0, 12.99)) },
    wheel: some(0.5), burnsFuel: some(0.4), warm: some(0.5), engineMap: 1 + Math.floor(between(0, 4.99)),
    ...(some(0.4) ? { water: between(0, 1.5), wetness: between(0, 1) } : {}),
    inputs: { throttle: course(seconds, () => (some(0.6) ? 1 : between(0, 1))), brake: course(seconds, () => (some(0.7) ? 0 : between(0, 1))), steer: course(seconds, () => (some(0.3) ? 0 : between(-0.6, 0.6))) },
    shifts: Array.from({ length: 3 }, () => [between(0.1, seconds), pick(["up", "down"] as const)]),
    events: [
      { at: 0, setup: { tyres: someTyres(), chassis: someChassis(0.4), compound: pick(["soft", "medium", "hard", "intermediate", "wet"] as const) } },
      { at: 0.2, s: between(0, 6000), speed: between(0, 55), lateral: between(-2, 2), keepTyres: some(0.5) },
    ],
  });
}
// Pulled by hand: a car without one (the R33) has no torque behind it. The Pro preset leaves a car the aids it raced with
DRIVES.push(
  { name: "the handbrake through a bend", car: "vw-scirocco-gtx", track: "pad", seconds: 14, frames: STEPS, wheel: true, inputs: { throttle: [[0, 1], [5, 1], [5.1, 0], [9, 0.7]], steer: [[0, 0], [4.6, 0], [5, 0.6], [7, -0.3], [8, 0], [10, -0.7], [12, 0]], handbrake: [[5.2, 0], [5.3, 1], [6.4, 1], [6.5, 0], [10, 0], [10.4, 0.45], [11.5, 0.45], [11.6, 0]] }, events: [{ at: 0.1, s: 300, speed: 22, lateral: 0, keepTyres: true }] },
  { name: "the handbrake with ABS and on a hill", car: "vw-scirocco-gtx", track: "hilly", seconds: 14, frames: UNEVEN, aids: { traction: 5, tractionCut: 5, abs: 5 }, inputs: { throttle: [[0, 0.8], [4, 0.8], [4.1, 0]], brake: [[4.1, 0], [4.2, 0.7], [7, 0.7], [7.1, 0]], handbrake: [[4.5, 0], [4.6, 1.4], [12, 1.4], [12.1, -1]] } },
  { name: "a handbrake that the R33 hasn't", car: R33, track: "pad", seconds: 6, frames: EVEN, inputs: { throttle: [[0, 1], [3, 1], [3.1, 0]], handbrake: [[2, 0], [2.1, 1]] } },
  { name: "the autopilot leaves the handbrake", car: "vw-scirocco-gtx", track: "pad", seconds: 5, frames: EVEN, autopilot: steady(1), inputs: { handbrake: steady(1) } },
  ...(["vw-scirocco-gtx", "bonneville", R33, R32] as const).map((car): Drive => ({
    name: `the Pro preset on the ${car}`, car, track: "pad", seconds: 12, frames: UNEVEN, pro: true,
    inputs: { throttle: [[0, 1], [4, 1], [4.1, 0], [6, 1]], brake: [[4, 0], [4.2, 1], [5.8, 1], [6, 0], [10, 0], [10.1, 1]], steer: [[1, 0], [2, 0.3], [3.5, 0]] },
    events: [{ at: 0.1, s: 300, speed: 25, lateral: 0, keepTyres: true }, { at: 3, setup: { tuner: { tcLevel: 6, tc2Level: 4, absLevel: 7, brakeBiasPct: 95 } } }],
  })),
  // The factory's ABS on little grip, and the player's own in the wet
  { name: "the R33 brakes onto the grass", car: R33, track: "pad", seconds: 9, frames: EVEN, aids: { traction: 0, tractionCut: 1, abs: 2 }, inputs: { brake: [[1, 0], [1.1, 1]], steer: [[0.5, 0.1], [2, 0.1], [3, -0.1]] }, events: [{ at: 0.1, s: 300, speed: 40, lateral: 5, keepTyres: true }] },
  ...([["bonneville", 0.1], ["vw-scirocco-gtx", 0.8], [R33, 0.8], [R32, 2]] as const).map(([car, water]): Drive => ({
    name: `the player's aids in ${water} mm on the ${car}`, car, track: "pad", seconds: 12, frames: EVEN, water, wetness: 1, aids: { traction: 4, tractionCut: 6, abs: 4 },
    inputs: { throttle: [[0, 1], [5, 1], [5.1, 0], [8.5, 1]], brake: [[5.1, 0], [5.3, 1], [8, 1], [8.1, 0]], steer: [[1, 0], [2, 0.35], [4, -0.2], [6, 0.15], [7, 0]] }, events: [{ at: 0.1, s: 500, speed: 24, lateral: 0, keepTyres: true }],
  })),
  // Laps in which the autopilot learns its corners, and one it takes over from a setup
  { name: "the R33 learns its corners", car: R33, track: "hilly", seconds: 250, frames: EVEN, autopilot: steady(1), pace: 1, learns: true },
  { name: "the R33 learns nothing on a damp road", car: R33, track: "hilly", seconds: 60, frames: EVEN, autopilot: steady(1), pace: 1, wetness: 0.08, learns: true },
  { name: "the Scirocco learns its corners", car: "vw-scirocco-gtx", track: "pad", seconds: 210, frames: EVEN, autopilot: steady(1), pace: 1, learns: true, events: [{ at: 150, s: 900, speed: 20, lateral: 1, keepTyres: true }] },
);
/** The garage's dials that turn one part each, far enough to feel: `key` is the car's name and what is set */
for (const [car, chassis] of [
  [R33, { casterFrontDeg: 4 }], [R33, { casterFrontDeg: -3 }], [R33, { diffPowerPct: 30, diffCoastPct: -25 }], [R33, { turboBoostPct: -30 }], [R33, { finalDrivePct: 10 }], [R33, { trackWidthFrontMm: 20, trackWidthRearMm: -30 }],
  [R33, { cornerPackerFrontMm: -15, cornerPackerRearMm: 20 }], [R32, { awdCentreLockPct: -50 }], [R32, { awdCentreLockPct: 50, turboBoostPct: -15 }], [R32, { chassisTorsionPct: -35 }], ["vw-scirocco-gtx", { chassisTorsionPct: 35, finalDrivePct: -12 }],
  ["bonneville", { casterFrontDeg: 6, diffPowerPct: 40 }], ["odd", { chassisTorsionPct: -35, trackWidthFrontMm: -20 }],
] as [Drive["car"], Partial<ChassisSetup>][])
  DRIVES.push({ name: `${Object.entries(chassis).map(([k, v]) => `${k} ${v}`).join(" and ")} on the ${car}`, car, track: "hilly", seconds: 14, frames: STEPS, wheel: true, aids: { traction: 0, tractionCut: 1, abs: 5 }, inputs: { throttle: [[0, 1], [7, 1], [7.1, 0], [9, 1]], brake: [[7, 0], [7.2, 0.9], [8.8, 0.9], [8.9, 0]], steer: [[0, 0], [2, 0.25], [4, -0.3], [6, 0], [9, 0.4], [12, -0.2]] }, events: [{ at: 0, setup: { chassis } }, { at: 0.1, s: 1500, speed: 30, lateral: 0, keepTyres: true }] });
// In the circuit's own weather: rain, a road that dries under the car, wind on the straights
for (const [car, track, weather, timeOfDay, timeScale, seed, seconds] of [
  ["vw-scirocco-gtx", "pad", "heavy_rain", "midday", 0, 1, 30], ["bonneville", "hilly", "light_rain", "dawn", 15, 1, 30], [R33, "pad", "drying", "afternoon", 60, 1, 60],
  [R32, "hilly", "dynamic", "golden_hour", 60, 4, 40], ["odd", "pad", "clear", "night", 1, 1, 20],
] as const)
  DRIVES.push({ name: `the ${car} in ${weather} weather`, car, track, seconds, frames: STEPS, wheel: true, weather: { weather, timeOfDay, timeScale, seed }, aids: { traction: 4, tractionCut: 6, abs: 4 },
    inputs: { throttle: [[0, 1], [9, 1], [9.1, 0], [13, 0.6]], brake: [[9, 0], [9.2, 0.8], [12, 0.8], [12.1, 0]], steer: [[0, 0], [2, 0.1], [5, -0.12], [8, 0], [13, 0.3], [18, -0.2], [25, 0.05]] },
    events: [{ at: 0.1, s: 700, speed: 30, lateral: 1.5, keepTyres: true }, { at: 15, s: 1200, speed: 25, lateral: -4, keepTyres: true }] });
for (const [car, weather] of [["vw-scirocco-gtx", "heavy_rain"], [R33, "drying"]] as const)
  DRIVES.push({ name: `the autopilot on the ${car} in ${weather} weather`, car, track: "pad", seconds: 45, frames: STEPS, autopilot: steady(1), pace: 1, weather: { weather, timeOfDay: "midday", timeScale: 5, seed: 1 } });
if (process.env.CAR) {
  const base = CARS.own.model === R32 ? R32 : R33;
  for (const d of DRIVES.splice(0).filter((d) => d.car === base)) DRIVES.push({ ...d, car: "own" });
}

// Down the made-up pit lanes: in at the entry and out at the end, running wide there, put down in a box, and past them
const LANE_IN = { s: 1580, speed: 16, lateral: 0, keepTyres: true };
DRIVES.push(
  { name: "down the pit lane on the limiter", car: "vw-scirocco-gtx", track: "pad", pits: 10, seconds: 48, frames: EVEN, wheel: true, limiter: [[0, 0], [5, 60], [40, 0]], follows: { lane: steady(0) }, inputs: { throttle: steady(0.7) }, events: [{ at: 0.1, ...LANE_IN }] },
  { name: "slowly down the pit lane", car: "bonneville", track: "pad", pits: 11, seconds: 40, frames: UNEVEN, limiter: [[0, 45]], follows: { lane: [[0, 0], [12, 0], [15, 3], [22, -3], [28, 0]] }, inputs: { throttle: steady(0.5) }, events: [{ at: 0.1, ...LANE_IN }] },
  { name: "into the pit entry and back onto the track", car: "vw-scirocco-gtx", track: "pad", pits: 10, seconds: 24, frames: EVEN, follows: { lap: [[0, 0], [1.5, 0], [4, 9.5], [6, 9.5], [8.5, 1], [12, 0]] }, inputs: { throttle: steady(0.25) }, events: [{ at: 0.1, s: 1560, speed: 16, lateral: 2, keepTyres: true }] },
  { name: "off the track by the pit entry twice", car: "bonneville", track: "pad", pits: 11, seconds: 22, frames: STEPS, wheel: true, follows: { lap: [[0, 9.6], [0.8, 9.6], [2, 1], [5, 1], [6.5, 9.2], [9, 0]] }, inputs: { throttle: steady(0.2) }, events: [{ at: 0.1, s: 1584, speed: 13, lateral: -9.6, keepTyres: true }] },
  { name: "beside the pit entry and back onto the track", car: "bonneville", track: "pad", pits: 10, leaveM: 80, seconds: 7, frames: STEPS, follows: { lap: [[0, 9.2], [1, 9.2], [2.4, 2], [6, 0]] }, inputs: { throttle: steady(0.2) }, events: [{ at: 0.1, s: 1622, speed: 13, lateral: 9.2, keepTyres: true }] },
  { name: "off the track beside the pit lane", car: "vw-scirocco-gtx", track: "pad", pits: 11, seconds: 16, frames: EVEN, follows: { lap: [[0, 0], [2, 0], [4, 9], [9, 10], [12, 0]] }, inputs: { throttle: steady(0.3) }, events: [{ at: 0.1, s: 1840, speed: 17, lateral: 3, keepTyres: true }] },
  { name: "put in a pit box and out", car: "vw-scirocco-gtx", track: "pad", pits: 10, seconds: 40, frames: EVEN, limiter: [[0, 0], [3, 60]], follows: { lane: steady(0) }, inputs: { throttle: [[0, 0.6], [2.9, 0.6], [3, 0], [5, 0], [6, 0.6]] }, events: [{ at: 3, box: 8 }, { at: 32, back: true }] },
  { name: "in the pit lane and out over the grass", car: "vw-scirocco-gtx", track: "pad", pits: 11, seconds: 30, frames: EVEN, limiter: steady(70), follows: { lane: [[0, 0], [16, 0], [22, -9], [30, -10]] }, inputs: { throttle: steady(0.8) }, events: [{ at: 0.1, ...LANE_IN }] },
  { name: "the autopilot past a pit lane", car: "vw-scirocco-gtx", track: "pad", pits: 10, seconds: 30, frames: EVEN, autopilot: steady(1), pace: 1, limiter: steady(60), events: [{ at: 0.1, s: 1510, speed: 40, lateral: 0, keepTyres: true }] }
);

/** A power cap, gear sets, ducts and a radiator that cost drag, coolant, a dial for slides, and an endurance car's ABS. With `LMDH` a hybrid too */
function raceDrives(cars: readonly (typeof AMG | typeof LC | typeof LMDH | typeof F1 | typeof F26)[]): Drive[] {
  const out: Drive[] = [];
  const START = { at: 0.1, s: 300, speed: 30, lateral: 0, keepTyres: true };
  const inputs: Drive["inputs"] = { throttle: [[0, 1], [6, 1], [6.1, 0], [9, 1]], brake: [[6.1, 0], [6.3, 1], [8.7, 1], [8.8, 0]], steer: [[1, 0], [2, 0.35], [4, -0.3], [5.5, 0.1], [7, 0.2], [8, 0], [10, 0.5]] };
  for (const car of cars) {
    out.push(
      { name: `the ${car}'s lap`, car, track: "pad", seconds: 75, frames: EVEN, autopilot: steady(1), pace: 1 },
      { name: `the ${car} over hills`, car, track: "hilly", seconds: 60, frames: UNEVEN, autopilot: steady(1), pace: 1.08, burnsFuel: true },
      { name: `the ${car} on its autopilot in rain`, car, track: "pad", seconds: 40, frames: EVEN, autopilot: steady(1), pace: 1, water: 0.8, wetness: 0.65, events: [{ at: 0, setup: { compound: "wet" } }] },
      { name: `the Pro preset on the ${car}`, car, track: "pad", seconds: 12, frames: UNEVEN, pro: true, inputs, events: [START, { at: 5, setup: { tuner: { tcLevel: 6, tc2Level: 4, tcSlipAngleLevel: 11, absLevel: 7 } } }] },
      { name: `the ${car} on keys`, car, track: "pad", seconds: 16, frames: UNEVEN, inputs: { throttle: steady(1), keys: WEAVE } },
    );
    for (const [k, [traction, slide, abs, water]] of ([[1, 1, 1, 0], [1, 0, 10, 0.6], [0, 9, 12, 0], [4, 12, 5, 0], [12, 3, 8, 1.2], [2, 6, 3, 0.2], [7, 7, 11, 0.05]] as const).entries())
      out.push({ name: `traction ${traction}, slide ${slide}, ABS ${abs} in ${water} mm on the ${car}`, car, track: "pad", seconds: 12, frames: k % 2 ? STEPS : EVEN, wheel: k % 2 === 1, aids: { traction, tractionCut: 1 + ((traction * 5) % 12), abs, slide }, ...(water ? { water, wetness: 1 } : {}), inputs, events: [START] });
    for (const chassis of [{ gearRatioSet: 1 }, { gearRatioSet: 1.6, finalDrivePct: 10 }, { brakeDuctFront: 3, brakeDuctRear: -2 }, { radiatorTapeSteps: -3 }] as Partial<ChassisSetup>[])
      out.push({ name: `${JSON.stringify(chassis)} on the ${car}`, car, track: "hilly", seconds: 14, frames: STEPS, wheel: true, inputs, events: [{ at: 0, setup: { chassis } }, START] });
    for (let i = 0; i < 6; i++) {
      const seconds = 16;
      out.push({
        name: `the ${car} by chance ${i + 1}`, car, track: pick(["pad", "hilly"] as const), seconds, frames: pick([EVEN, UNEVEN, STEPS, [0.007]]),
        aids: { traction: Math.floor(between(0, 12.99)), tractionCut: Math.floor(between(1, 12.99)), abs: Math.floor(between(0, 12.99)), slide: Math.floor(between(0, 12.99)) },
        wheel: some(0.5), burnsFuel: some(0.4), warm: some(0.5), engineMap: 1 + Math.floor(between(0, 4.99)), ...(some(0.4) ? { water: between(0, 1.5), wetness: between(0, 1) } : {}),
        inputs: { throttle: course(seconds, () => (some(0.6) ? 1 : between(0, 1))), brake: course(seconds, () => (some(0.7) ? 0 : between(0, 1))), steer: course(seconds, () => (some(0.3) ? 0 : between(-0.5, 0.5))) },
        shifts: Array.from({ length: 3 }, () => [between(0.1, seconds), pick(["up", "down"] as const)]),
        events: [{ at: 0, setup: { aero: pick(["low_downforce", "balanced", "high_downforce"] as const), tyres: someTyres(), chassis: someChassis(0.6) } }, { at: 0.2, s: between(0, 6000), speed: between(0, 65), lateral: between(-2, 2), keepTyres: some(0.5) }],
      });
    }
  }
  return out;
}
/** Its motor's dials, turned as it goes, its battery and fuel over a long run, and out of the pits without the engine */
function hybridDrives(): Drive[] {
  const START = { at: 0.1, s: 300, speed: 30, lateral: 0, keepTyres: true };
  const inputs: Drive["inputs"] = { throttle: [[0, 1], [6, 1], [6.1, 0], [9, 1], [15, 1], [15.1, 0], [18, 0], [18.1, 0.7]], brake: [[6.1, 0], [6.3, 1], [8.7, 1], [8.8, 0], [15.1, 0], [15.3, 0.4], [17.9, 0.4], [18, 0]], steer: [[1, 0], [2, 0.35], [4, -0.3], [5.5, 0.1], [7, 0.2], [8, 0], [10, 0.4], [14, -0.2]] };
  const out: Drive[] = [
    { name: "the hybrid's dials turned as it goes", car: LMDH, track: "pad", seconds: 22, frames: UNEVEN, burnsFuel: true, inputs,
      events: [START, { at: 2, setup: { tuner: { motorDeployKw: 0 } } }, { at: 5, setup: { tuner: { regenKw: 61 } } }, { at: 9.5, setup: { tuner: { motorDeployKw: 33.4, regenKw: 999 } } }, { at: 16, setup: { tuner: { regenKw: -5, engineMap: 3 } } }] },
    { name: "the hybrid started again from the grid", car: LMDH, track: "pad", seconds: 20, frames: EVEN, burnsFuel: true, inputs: { throttle: steady(1), keys: WEAVE }, events: [{ at: 9, grid: 2, race: true }, { at: 14, fuel: 40 }] },
    { name: "the hybrid's long run", car: LMDH, track: "pad", seconds: 90, frames: EVEN, autopilot: steady(1), pace: 1, burnsFuel: true },
  ];
  for (const box of [0, 1]) out.push({ name: `the hybrid's motor out of pit box ${box + 1}`, car: LMDH, track: "pad", seconds: 24, frames: EVEN, pits: 10, follows: { lane: steady(0) }, inputs: { throttle: box ? steady(1) : [[0, 0.3], [12, 1]] }, burnsFuel: true, events: [{ at: 0.1, box }] });
  return out;
}

/** A Formula 1 car's modes, boost, flaps and differential, over its laps' limits */
function formulaDrives(): Drive[] {
  const START = { at: 0.1, s: 5200, speed: 60, lateral: 0, keepTyres: true };
  const flaps = Array.from({ length: 30 }, (_, i) => 0.7 + i * 1.9);
  const inputs: Drive["inputs"] = { throttle: [[0, 1], [6, 1], [6.1, 0], [9, 1], [15, 1], [15.1, 0], [18, 0], [18.1, 0.7]], brake: [[6.1, 0], [6.3, 1], [8.7, 1], [8.8, 0], [15.1, 0], [15.3, 0.4], [17.9, 0.4], [18, 0]], steer: [[1, 0], [2, 0.05], [4, -0.05], [5.5, 0.1], [7, 0.1], [8, 0], [10, 0.1], [14, -0.1]] };
  return [
    { name: "the modes turned as it goes", car: F1, track: "pad", seconds: 24, frames: UNEVEN, burnsFuel: true, inputs, flaps,
      events: [START, { at: 2, setup: { tuner: { ersMode: "PSH", brakeBiasPct: 57.3 } } }, { at: 5, setup: { tuner: { ersMode: "CHR", diffEntry: 1, diffMid: 11.6, diffExit: 30 } } }, { at: 9.5, setup: { tuner: { ersMode: "LIC", brakeMigrationPct: 4 } } }, { at: 16, setup: { tuner: { ersMode: "BAL", engineMap: 4, diffMid: 2 } } }] },
    { name: "boost, held and by the button", car: F1, track: "pad", seconds: 26, frames: UNEVEN, flaps, inputs: { ...inputs, push: [[0, 0], [1, 0], [1.01, 1], [3, 1], [3.01, 0]] }, events: [START, { at: 4, boost: true }, { at: 10, boost: true }, { at: 13, boost: true }, { at: 17, boost: true }, { at: 19, s: 100, speed: 50, lateral: 1, keepTyres: true }, { at: 21, boost: true }] },
    { name: "the flaps against a limiter", car: F1, track: "pad", seconds: 20, frames: STEPS, wheel: true, flaps, limiter: [[0, 0], [5, 120], [9, 0]], inputs: { throttle: steady(1), steer: [[0, 0]] }, events: [START] },
    { name: "a Formula 1 car started again from the grid", car: F1, track: "pad", seconds: 20, frames: EVEN, burnsFuel: true, flaps, inputs: { throttle: steady(1), keys: WEAVE }, events: [{ at: 9, grid: 2, race: true }, { at: 14, fuel: 40 }] },
    { name: "a Formula 1 car's long run", car: F1, track: "pad", seconds: 190, frames: EVEN, autopilot: steady(1), pace: 1, burnsFuel: true },
  ];
}

/** The rules of 2026 as a race goes, and what computer drivers do with their batteries */
function drivesOf2026(): Drive[] {
  const START = { at: 0.1, s: 5200, speed: 60, lateral: 0, keepTyres: true };
  const flaps = Array.from({ length: 60 }, (_, i) => 0.7 + i * 1.9);
  const inputs: Drive["inputs"] = { throttle: [[0, 1], [6, 1], [6.1, 0], [9, 1], [15, 1], [15.1, 0], [18, 0], [18.1, 0.7], [24, 1]], brake: [[6.1, 0], [6.3, 1], [8.7, 1], [8.8, 0], [15.1, 0], [15.3, 0.4], [17.9, 0.4], [18, 0]], steer: [[1, 0], [2, 0.05], [4, -0.05], [5.5, 0.1], [7, 0.1], [8, 0], [10, 0.1], [14, -0.1], [16, 0]], push: [[0, 0], [3, 0], [3.01, 1], [5, 1], [5.01, 0], [19, 0], [19.01, 1], [23, 1], [23.01, 0]] };
  const race: Drive["control"] = [[0, true, true, false], [60, true, true, true], [66, true, true, false], [110, true, false, false], [160, false, true, false]];
  const battery: Drive["battery"] = [[0, null], [15, "attack"], [40, "conserve"], [55, "balanced"], [80, "attack"], [120, "conserve"], [150, "attack"]];
  const out: Drive[] = [
    { name: "the modes of 2026 turned as it goes", car: F26, track: "pad", seconds: 24, frames: UNEVEN, burnsFuel: true, inputs, flaps,
      events: [START, { at: 2, setup: { tuner: { ersMode: "PSH", brakeBiasPct: 57.3 } } }, { at: 5, setup: { tuner: { ersMode: "CHR", diffEntry: 1, diffMid: 11.6, diffExit: 30 } } }, { at: 9.5, setup: { tuner: { ersMode: "LIC", brakeMigrationPct: 4 } } }, { at: 16, setup: { tuner: { ersMode: "BAL", engineMap: 4, diffMid: 2 } } }] },
    { name: "the button of the boost in 2026", car: F26, track: "pad", seconds: 12, frames: UNEVEN, flaps, inputs, events: [START, { at: 2, boost: true }, { at: 9, boost: true }] },
    { name: "a car of 2026 started again from the grid", car: F26, track: "pad", seconds: 20, frames: EVEN, burnsFuel: true, flaps, control: [[8, true, false, false]], inputs: { throttle: steady(1), keys: WEAVE, push: steady(1) }, events: [{ at: 9, grid: 2, race: true }, { at: 14, fuel: 40 }] },
    { name: "the run-up to a lap against time", car: F26, track: "pad", seconds: 60, frames: EVEN, autopilot: steady(1), pace: 1, againstTime: true, flaps, events: [{ at: 30, s: 6000, speed: 50, lateral: 0, keepTyres: true }] },
    { name: "low grip in 2026", car: F26, track: "pad", seconds: 50, frames: STEPS, autopilot: steady(1), pace: 1, weather: { weather: "light_rain", timeOfDay: "midday", timeScale: 5, seed: 1 }, flaps, control: [[20, true, true, false]], inputs: { throttle: steady(1), push: [[0, 0], [10, 0], [10.01, 1], [14, 1], [14.01, 0]] }, overtake: [30] },
    { name: "the overtake mode by the driver", car: F26, track: "pad", seconds: 190, frames: EVEN, autopilot: [[0, 1]], pace: 1, flaps, control: race, overtake: [20, 62, 80, 84, 88, 130, 150] },
    { name: "the overtake mode by itself", car: F26, track: "hilly", seconds: 40, frames: EVEN, inputs: { throttle: [[0, 1], [20, 1], [20.1, 0.97], [24, 0.97], [24.1, 1]] }, flaps, control: [[0, true, true, false]], events: [{ at: 0.1, s: 5600, speed: 70, lateral: 0, keepTyres: true }, { at: 8, s: 5600, speed: 70, lateral: 0, keepTyres: true }, { at: 16, s: 5650, speed: 75, lateral: 0, keepTyres: true }, { at: 24, s: 1850, speed: 75, lateral: 0, keepTyres: true }], overtake: [18] },
    { name: "the overtake mode never by itself", car: F26, track: "hilly", seconds: 20, frames: EVEN, noneByItself: true, inputs: { throttle: steady(1) }, control: [[0, true, true, false]], events: [{ at: 0.1, s: 5600, speed: 70, lateral: 0, keepTyres: true }, { at: 8, s: 5600, speed: 70, lateral: 0, keepTyres: true }] },
  ];
  for (const [car, skill] of [[F26, 100], [F26, 60], [F1, 85], [LMDH, 85]] as const)
    out.push({ name: `the ${car}'s battery in a race at skill ${skill}`, car, track: "pad", seconds: 190, frames: EVEN, autopilot: steady(1), pace: 1, flaps, control: race, battery, skill });
  return out;
}

// ---- Driving them

interface PitMade {
  pitLane: unknown;
  mesh: unknown;
  pitboxes?: number;
}
const PITS = (JSON.parse(readFileSync(path.join(ROOT, "native/tests/pit_road_reference.json"), "utf8")) as { circuits: PitMade[] }).circuits;
const pitModels = new Map<number, { ground: TrackColliderQuery; walls: TrackWallQuery }>();
/** Read before the drives are */
const pitRoots = new Map<number, THREE.Group>();
/** The ground and the walls as the game has them, for the circuit that is set */
function pitModel(k: number) {
  let made = pitModels.get(k);
  if (!made) {
    const { ground, walls } = trackColliders(pitRoots.get(k)!);
    if (!ground) throw new Error("no ground");
    pitModels.set(k, (made = { ground, walls }));
  }
  return made;
}

/** The steer that takes the car to where it should be some metres on */
function steerTo(sim: F12026CarSim, d: Drive, now: number): number {
  const track = getActiveTrackData();
  const lane = track.pitLane!;
  const v = sim.vehicle;
  const ahead = 7 + 0.35 * v.speedMs;
  const f = new THREE.Vector3(0, 0, 1).applyQuaternion(v.quaternion);
  const { lane: byLane, lap, until } = d.follows!;
  let x = 0;
  let z = 0;
  if (byLane && now >= (until ?? 0)) {
    const at = lane.pointAt(lane.nearestLaneM(v.position.x, v.position.z).laneM + ahead);
    const right = courseAt(byLane, now);
    [x, z] = [at.x - at.tz * right, at.z + at.tx * right];
  } else {
    const at = track.getSampleAtDistance((((sim.sMeters + ahead) % track.totalLengthM) + track.totalLengthM) % track.totalLengthM);
    // On the side of the lane
    const right = courseAt(lap!, now) * lane.side;
    [x, z] = [at.position.x + at.binormal.x * right, at.position.z + at.binormal.z * right];
  }
  const dx = x - v.position.x;
  const dz = z - v.position.z;
  const right = dx * -f.z + dz * f.x;
  return Math.max(-0.8, Math.min(0.8, Math.atan((2 * 2.6 * right) / (dx * dx + dz * dz)) / 0.55));
}

function circuit(track: keyof typeof TRACKS, climb?: Climb, samples?: number, pits?: number, leaveM?: number) {
  const raw = JSON.parse(readFileSync(path.join(ROOT, TRACKS[track]), "utf8"));
  if (climb) raw.metadata.pointToPoint = climb;
  if (pits !== undefined) {
    const made = PITS[pits];
    raw.pitLane = leaveM === undefined ? made.pitLane : { ...(made.pitLane as object), leaveM };
    raw.metadata.mesh = made.mesh;
    if (made.pitboxes !== undefined) raw.metadata.pitboxes = made.pitboxes;
  }
  // The pad's model's circuit: its lines (m) swing out to the left past where the model's road is short, and to the
  // right past its tall kerb (pad-model.ts)
  if (track === "padModel")
    for (const p of raw.samples) {
      const swing = p.s > 900 && p.s < 1300 ? -6.5 * Math.sin((Math.PI * (p.s - 900)) / 400) : p.s > 1420 && p.s < 1620 ? 6.5 * Math.sin((Math.PI * (p.s - 1420)) / 200) : null;
      if (swing !== null) for (const key of ["ro", "roGt3", "roRoad"]) if (key === "ro" || key in p) p[key] = swing;
    }
  setActiveTrack(track === "hilly" ? "hilly" : "test_pad", raw as RawTrackJson);
  return getActiveTrackData(samples);
}

/** Straight between the points, and level before and after them */
function courseAt(of: Course, t: number): number {
  if (t <= of[0][0]) return of[0][1];
  for (let i = 1; i < of.length; i++) {
    const [from, a] = of[i - 1];
    const [to, b] = of[i];
    if (t < to) return a + (b - a) * ((t - from) / (to - from));
  }
  return of[of.length - 1][1];
}
/** The last point's value */
const switchAt = (of: Course, t: number): boolean => (of.findLast(([from]) => t >= from)?.[1] ?? 0) !== 0;

interface Insides {
  fuelKg: number;
  tcCut: number;
  absCut: number;
}

const traced = process.argv.includes("--traces") ? process.argv.slice(process.argv.indexOf("--traces") + 1) : null;
const tracesDir = path.join(ROOT, "native/traces/reference");
if (traced) mkdirSync(tracesDir, { recursive: true });
const orNothing = (x: number | null): number => x ?? NaN;

const SURFACE_NAMES = ["asphalt", "kerb", "runoff", "grass"];
/** The telemetry packet's numbers (`telemetry-out.ts`), all but the ones the game gives it (car, circuit, clock, the car's figures) */
function packetNumbers(p: TelemetryOutPacket): number[] {
  return [
    p.speedKmh, p.rpm, p.gear, p.throttle, p.brake, p.steer, p.clutch, p.gLat, p.gLon, p.gVert, p.yawRate, p.pitch, p.roll,
    p.ersPct, Number(p.boost), Number(p.drs), ["", "Z_MODE", "X_MODE"].indexOf(p.aeroMode), p.fuelKg,
    ...p.tyreTempC, ...p.tyrePsi, ...p.tyreWearPct, ...p.brakeTempC, ...p.wheelSlip, ...p.suspTravelMm,
    ...p.surface.map((k) => SURFACE_NAMES.indexOf(k)), p.lap, p.lapTimeMs, p.lastLapMs, p.bestLapMs, p.position, p.trackPos,
    Number(p.kerb), Number(p.offTrack), Number(p.abs), Number(p.tc), p.ffb, p.oversteerPct, p.understeerPct,
  ];
}
const packetAngles = { pitchRad: 0, rollRad: 0 };

function run(drive: Drive, index: number) {
  const sim = new F12026CarSim(circuit(drive.track, drive.climb, undefined, drive.pits, drive.leaveM), null, CARS[drive.car]);
  // What the made-up driver steers, as it goes: a point each 0.2 s, straight between
  const steered: Course = [[0, 0]];
  const d: Drive = drive.follows ? { ...drive, inputs: { ...drive.inputs, steer: steered } } : drive;
  const own = sim as unknown as Insides;
  const v = sim.vehicle;
  // On the Test Pad's made-up model (tools/pad-model.ts): the car on its fitted ground and the autopilot's edges from it,
  // as attachColliders puts them, and its walls
  if (d.track === "padModel") {
    v.setGround(padGround());
    v.setWalls(padModelWalls!);
    (sim as unknown as { walls: TrackWallQuery | null }).walls = padModelWalls!.segments.length > 0 ? padModelWalls : null;
    (sim as unknown as { collider: TrackColliderQuery }).collider = padGround();
  }
  if (d.pits !== undefined) {
    const { ground, walls } = pitModel(d.pits);
    v.setGround(ground);
    v.setWalls(walls);
    (sim as unknown as { walls: TrackWallQuery | null }).walls = walls.segments.length > 0 ? walls : null;
    (sim as unknown as { collider: TrackColliderQuery }).collider = ground;
  }
  const realism = { tyreWearScale: 1, thermalGripScale: 1, wetSeverity: 1, fuelUse: d.burnsFuel ?? false, coldGarageStart: !d.warm };
  const env = d.weather ? new TrackEnvironment(getActiveTrackData(), d.weather) : null;
  if (env) {
    env.setSimRealism(realism);
    sim.aiAutoTyres = false;
  }
  const t = sim.telemetry;
  if (d.aids) [sim.tcLevel, sim.tc2Level, sim.absLevel] = [d.aids.traction, d.aids.tractionCut, d.aids.abs];
  if (d.aids?.slide !== undefined) sim.tcSlipAngleLevel = d.aids.slide;
  if (d.pro) sim.assistPreset = "pro";
  sim.autoGearbox = !d.manual;
  sim.autoClutch = !d.clutchPedal;
  sim.restInNeutral = d.restsInNeutral ?? false;
  sim.aiPaceScale = d.pace ?? 0.8;
  sim.setSimRealism(realism);
  v.engineMap = d.engineMap ?? 1;
  v.tyreBlankets = d.blankets ?? null;
  v.waterMm = d.water ?? 0;
  v.wetness = d.wetness ?? 0;
  sim.aiAutopilot = switchAt(d.autopilot ?? steady(0), 0);
  sim.gamepadAssistEnabled = d.stickAssist ?? true;
  const assist = {
    stick: { ...DEFAULT_DEVICE_ASSIST_TUNING, steeringRate: 0.5, ...d.assist?.stick },
    keys: { ...DEFAULT_DEVICE_ASSIST_TUNING, steerRiseS: KB_STEER_RISE_S, steerReturnS: KB_STEER_RETURN_S, ...d.assist?.keys },
  };
  sim.steeringAssist.settings = steeringAssistSettings(assist.stick, assist.keys);
  // As the game does with each car
  if (d.car === F26) sim.setOvertakingRules("straight-mode-2026");
  sim.autoOvertake = !d.noneByItself;
  sim.setEnergySession(d.againstTime ?? false);
  if (d.skill !== undefined) sim.aiSkill = d.skill;
  sim.resetToStartGrid(false);

  let given: VehicleInputs = { throttle: 0, brake: 0, steer: 0 };
  const step = v.step.bind(v);
  v.step = (dt, inputs) => {
    // A copy: the car goes on to change its own
    given = structuredClone(inputs);
    step(dt, inputs);
  };

  const reader = new StateReader([]);
  const add = (name: string, read: () => number | boolean) => reader.value(name, () => Number(read()));
  for (const name of ["throttle", "brake", "steer"] as const) add(`input.${name}`, () => given[name]);
  add("input.ignitionCut", () => given.ignitionCut ?? 1);
  add("input.clutch", () => given.clutch ?? 0);
  add("input.handbrake", () => given.handbrake ?? 0);
  for (let i = 0; i < 4; i++) add(`input.brakeWheelScale[${i}]`, () => given.brakeWheelScale?.[i] ?? 1);
  for (const of of ["position", "velocity", "angularVelocity"] as const) for (const axis of ["x", "y", "z"] as const) add(`vehicle.${of}.${axis}`, () => v[of][axis]);
  for (const axis of ["x", "y", "z", "w"] as const) add(`vehicle.quaternion.${axis}`, () => v.quaternion[axis]);
  for (const name of ["gear", "engineOmega", "fuelKg", "totalMassKg"] as const) add(`vehicle.${name}`, () => (v as unknown as Record<string, number>)[name]);
  for (const w of v.wheels) for (const name of ["omega", "fz", "slipRatio", "surfaceTempC", "pressurePsi", "coldPressurePsi"] as const) add(`wheel.${w.name}.${name}`, () => w[name]);
  for (const name of ["sMeters", "lateralOffsetM", "vxMs", "vyMs", "yawRateRadS", "steerAngleNorm", "wheelRotationRad"] as const) add(`sim.${name}`, () => sim[name]);
  for (const axis of ["x", "y", "z"] as const) add(`sim.worldPosition.${axis}`, () => sim.worldPosition[axis]);
  add("sim.wallHardHits", () => (sim as unknown as { wallHardHits: number }).wallHardHits);
  for (const name of ["lapCount", "currentLapTimeMs", "lapInvalid", "offTrack", "outLap", "topSpeedThisLapKmh", "allTimeTopSpeedKmh"] as const) add(`sim.${name}`, () => t[name] as number | boolean);
  add("sim.lastLapTimeMs", () => orNothing(t.lastLapTimeMs));
  add("sim.bestLapTimeMs", () => orNothing(t.bestLapTimeMs));
  add("sim.lastLapValid", () => t.lastLapValid ?? true);
  for (let i = 0; i < 3; i++) add(`sim.sectorTimesMs[${i}]`, () => t.sectorTimesMs[i]);
  for (let i = 0; i < 3; i++) add(`sim.bestSectorTimesMs[${i}]`, () => orNothing(t.bestSectorTimesMs[i]));
  add("sim.fuelKg", () => own.fuelKg);
  add("sim.tcCut", () => own.tcCut);
  add("sim.absCut", () => own.absCut);
  // What the braking guide shown to the player follows
  // (from the first frame on: the web's car hasn't felt the weather before)
  let frames = 0;
  add("guide.grip", () => (frames ? t.guideGrip! : 0));
  add("guide.massKg", () => (frames ? t.guideMassKg! : 0));
  add("guide.twentieths", () => (frames ? (sim as unknown as { brakingGuideGripBucket: number }).brakingGuideGripBucket : 0));
  // What the car's sound hears of the driveshafts
  add("sim.driveshaftRadS", () => t.driveshaftRadS!);
  add("sim.driveshaftTorqueNm", () => t.driveshaftTorqueNm!);

  add("extra.battery", () => (CARS[d.car].hasErs ? v.ersEnergyJ : 0));
  const formula = CARS[d.car].hasErs && !CARS[d.car].config.hybridDials;
  add("extra.lapDriven", () => (formula ? v.lapDeployJ : 0));
  add("extra.lapCharged", () => (formula ? v.lapHarvestJ : 0));
  add("extra.flaps", () => v.drsBlend);
  add("extra.flapsMay", () => CARS[d.car].hasDrs && v.telemetry.drsAvailable);
  add("sim.pushes", () => (sim as unknown as { pushActive: boolean }).pushActive);

  if (d.car === F26) {
    const inside = sim as unknown as { overtakeInUse: boolean; overtakeAutoNow: boolean; overtake: { earned: boolean; activations: number } };
    add("sim.overtakes", () => inside.overtakeInUse);
    add("sim.overtakesByItself", () => inside.overtakeAutoNow);
    add("sim.overtakeEarned", () => inside.overtake.earned);
    add("sim.overtakeLaps", () => inside.overtake.activations);
    add("extra.limited", () => v.ersClipping);
  }

  const keep = traced !== null && (traced.length === 0 || traced.includes(d.name));
  const rows: Float64Array[] = [];
  const hash = new Hash();
  const hashes: string[] = [];
  const seen = { off: 0, least: 1, leastAbs: 1, moves: 0 };
  let walled = 0;
  const look = () => {
    const row = new Float64Array(reader.columns.length);
    reader.read(row, 0);
    if (keep) rows.push(row);
    for (const y of row) hash.add(y);
    if (t.offTrack) seen.off++;
    seen.least = Math.min(seen.least, own.tcCut);
    seen.leastAbs = Math.min(seen.leastAbs, own.absCut);
    if (frames % CHUNK === 0) hashes.push(hash.text);
  };
  look();
  // The wheel's force, after each step
  const feel = d.frames === STEPS && !d.autopilot ? new FfbShaper() : null;
  const force = feel ? { settings: FORCE_SETTINGS[index % FORCE_SETTINGS.length], hash: new Hash() } : null;
  /** Frames in which each part of the force did something */
  const felt = { kerb: 0, abs: 0, rough: 0, slide: 0, shift: 0, guard: 0, softLock: 0, most: 0 };
  // How the tyres stand, for drawing them; without the size of one that was never loaded
  const stands = new Hash();
  const stand = () => {
    for (let i = 0; i < 4; i++) {
      const vis = sim.tyreVisuals[[1, 0, 3, 2][i]];
      const w = v.wheels[i];
      const hub = vis.hubInCar!;
      const foot = vis.contactInCar!;
      for (const y of [hub.x, hub.y, hub.z, vis.hubRateInCarMs!, foot.x, foot.y, foot.z, w.loadedRadius > 0 ? vis.loadedRadiusM + Math.max(0, w.deflection) : 0, vis.verticalDeflectionM, Number(vis.onRoad), vis.carcassDeflectionXM!, vis.carcassDeflectionYM!, vis.spinVelRadS!, sim.telemetry.suspensionTravelMm[i]]) stands.add(y);
    }
    stands.add(sim.telemetry.chassisVerticalG!);
  };
  // Where it is in the pit lane
  const pits = new Hash();
  // The telemetry packet sent out after each frame (telemetry-out.ts), of the car as the frame left it
  const packets = new Hash();
  const visits = { lane: 0, limited: 0, joins: 0, off: 0 };
  let inLane = false;
  let now = 0;
  const events = [...(d.events ?? [])];
  const shifts = [...(d.shifts ?? [])].sort((a, b) => a[0] - b[0]);
  events.sort((a, b) => a.at - b.at);
  const presses = [...(d.flaps ?? [])];
  const overtakes = [...(d.overtake ?? [])];
  while (now < d.seconds) {
    sim.aiAutopilot = switchAt(d.autopilot ?? steady(0), now);
    const said = d.control?.findLast(([from]) => now >= from);
    if (d.control) sim.raceControl = { racing: said?.[1] ?? false, earnedAtDetection: () => said?.[2] ?? false, aidsLocked: said?.[3] ?? false };
    if (d.battery) sim.aiErsIntent = d.battery.findLast(([from]) => now >= from)?.[1] ?? null;
    while (events.length && events[0].at <= now) {
      const e = events.shift()!;
      if ("grid" in e) sim.resetToStartGrid(false, e.grid, undefined, e.race);
      else if ("s" in e) sim.teleportToDistance(e.s, e.speed, e.lateral, e.keepTyres);
      else if ("box" in e) {
        const lane = getActiveTrackData().pitLane!;
        const box = lane.boxes[e.box];
        sim.restorePose({ x: box.x, z: box.z, yawRad: box.yawRad, speedMs: 0, s: lane.trackSAt(box.laneM), pitLane: true });
      } else if ("back" in e) {
        const grid = getActiveTrackData().spawnGrid;
        const slot = grid[grid.length - 1];
        sim.restorePose({ x: slot.position[0], z: slot.position[2], yawRad: slot.yawRad, speedMs: 0, s: slot.s });
      } else if ("fuel" in e) v.setFuelMass((own.fuelKg = e.fuel));
      else if ("setup" in e) {
        if (e.setup.tyres) sim.setTyreSetup(e.setup.tyres);
        if (e.setup.compound) sim.tireCompound = e.setup.compound;
        if (e.setup.aero) sim.aeroPreset = e.setup.aero;
        if (e.setup.chassis) sim.applyChassisSetup({ ...DEFAULT_CHASSIS_SETUP, ...e.setup.chassis });
        // The electronics' dials last, as the garage turns them
        if (e.setup.tuner) sim.setLiveTuner(e.setup.tuner);
      }
      else if ("boost" in e) sim.activateBoostOverride();
      else if ("lift" in e) {
        v.position.y += e.lift;
        v.angularVelocity.add(new THREE.Vector3(...e.spin));
      } else v.velocity.x = NaN;
    }
    if (d.follows && now >= steered[steered.length - 1][0]) steered.push([now + 0.2, steerTo(sim, d, now)]);
    const limit = d.limiter?.findLast(([from]) => now >= from)?.[1] ?? 0;
    sim.speedLimiterMs = limit > 0 ? limit / 3.6 : undefined;
    const at = (name: keyof NonNullable<Drive["inputs"]>) => (d.inputs?.[name] ? courseAt(d.inputs[name], now) : 0);
    const has = (name: keyof NonNullable<Drive["inputs"]>) => d.inputs?.[name] !== undefined;
    const steering = {
      steerLeft: 0,
      steerRight: 0,
      ...(has("steer") || !(has("keys") || has("stick")) ? { analogSteer: at("steer") } : {}),
      ...(has("keys") ? { kbSteer: at("keys") } : {}),
      ...(has("stick") ? { padSteer: at("stick") } : {}),
    };
    const shift = { shiftUp: false, shiftDown: false, neutral: false, selectGear: undefined as -1 | 1 | undefined };
    while (shifts.length && shifts[0][0] <= now) {
      const what = shifts.shift()![1];
      if (what === "up") shift.shiftUp = true;
      if (what === "down") shift.shiftDown = true;
      if (what === "neutral") shift.neutral = true;
      if (what === "first" || what === "reverse") shift.selectGear = what === "first" ? 1 : -1;
    }
    const toggleXMode = presses.length > 0 && presses[0] <= now;
    if (toggleXMode) presses.shift();
    const overtake = overtakes.length > 0 && overtakes[0] <= now;
    if (overtake) overtakes.shift();
    const dt = d.frames[frames % d.frames.length];
    env?.update(dt, [sim]);
    sim.step(dt, { throttle: at("throttle"), brake: at("brake"), clutch: at("clutch"), clutchBound: !d.noClutch, ...(has("handbrake") ? { handbrake: at("handbrake") } : {}), ...steering, steerRim: d.wheel ?? false, ...shift, toggleXMode, overtake, manualOverride: at("push") > 0.5 });
    if (feel && force) {
      const rimDeg = d.wheel && has("steer") ? at("steer") * RIM_PER_STEER : null;
      const out = feel.shape({ telemetry: { ...t, f12026: { ...t.f12026!, carId: d.car === R33 || d.car === R32 || d.car === AMG || d.car === LC || d.car === LMDH || d.car === F1 || d.car === F26 ? d.car : d.car === "own" ? CARS.own.model! : SHIFT_CAR } }, wheel: force.settings, dtS: dt, rimDeg, carLockDeg: RIM_LOCK, hwDamper: false });
      felt.kerb += Number(out.kerb > 0);
      felt.abs += Number(out.abs > 0);
      felt.rough += Number(out.rough > 0);
      felt.slide += Number(out.slide > 0);
      felt.shift += Number(out.shift > 0);
      felt.guard += Number(out.collisionGuard > 0);
      felt.softLock += Number(rimDeg !== null && Math.abs(rimDeg) > RIM_LOCK / 2);
      felt.most = Math.max(felt.most, Math.abs(out.force));
      for (const y of [out.force, out.shaped, ...(out.subframes ?? [NaN]), out.kerb, out.kerbHz, out.abs, out.rough, out.slide, out.shift, out.downforceMult, out.collisionGuard, out.gyroFactor]) force.hash.add(y);
    }
    now += dt;
    frames++;
    if ((v as unknown as { wallContactNow: boolean }).wallContactNow) walled++;
    look();
    stand();
    const spot = t.pitLane;
    for (const y of spot ? [spot.laneM, spot.offsetM, Number(spot.inLimitZone)] : [-1]) pits.add(y);
    chassisAngles(v.quaternion, packetAngles);
    const packet = buildTelemetryPacket(t, { car: "", track: "", maxRpm: 0, yawRateRadS: sim.yawRateRadS, ...packetAngles, nowMs: 0 });
    for (const y of packetNumbers(packet)) packets.add(y);
    visits.lane += Number(!!spot);
    visits.limited += Number(!!spot?.inLimitZone);
    visits.joins += Number(!!spot && !inLane);
    visits.off += Number(t.offTrack);
    inLane = !!spot;
  }
  if (d.pits !== undefined) console.error(`${d.name}: ${JSON.stringify(visits)}`);
  hashes.push(hash.text);
  if (keep) writeTrace(path.join(tracesDir, `${d.name.replaceAll(/[^a-z0-9]+/gi, "-")}.lctrace`), packTrace({ scenario: d.name, description: "", ground: d.track, car: d.car, tickS: 0, physicsVersion: 0, node: process.versions.node, v8: process.versions.v8 } as never, reader.columns, rows, []));
  if (force) console.error(`${d.name}: force ${JSON.stringify(felt)}`);
  if (walled) console.error(`${d.name}: against a wall ${walled} frames, ${(sim as unknown as { wallHardHits: number }).wallHardHits} hard hits at the end`);
  console.error(`${d.name}: ${frames} frames, at ${sim.sMeters.toFixed(0)} m, ${(v.speedMs * 3.6).toFixed(0)} km/h, lap ${t.lapCount}, last ${t.lastLapTimeMs?.toFixed(0)}, best ${t.bestLapTimeMs?.toFixed(0)}, off ${seen.off}, traction ${seen.least.toFixed(2)}, ABS ${seen.leastAbs.toFixed(2)}, fuel ${own.fuelKg.toFixed(2)}`);
  // The sliders as the assist got them; JSON has no NaN, so a broken one is written as null
  return { ...d, ...(d.assist ? { assist } : {}), hashes, ...(d.learns ? { corners: sim.ownCornerGains() } : {}), ...(force ? { force: { settings: force.settings, hash: force.hash.text } } : {}), stands: stands.text, packets: packets.text, ...(d.pits !== undefined ? { pitted: pits.text } : {}), names: reader.columns.map((c) => c.name) };
}

// ---- Laps timed on ways round that no car could drive

interface Way {
  track: keyof typeof TRACKS;
  climb?: Climb;
  seed: number;
  race: boolean;
  from: number;
  /** Times how often it jumps and leaves the road */
  wild: number;
}
interface Timing {
  s: number;
  prevS: number;
  simTimeMs: number;
  lapStartMs: number;
  lapValid: boolean;
  lineCrossingStartsLap: boolean;
  updateTiming(dt: number): void;
}

const WAYS: Way[] = [];
for (let i = 0; i < 24; i++) WAYS.push({ track: i % 2 ? "hilly" : "pad", ...(i % 3 === 2 ? { climb: i % 2 ? { finishS: 2100, endS: 2500, startS: 6000 } : { finishS: 1200, endS: 1300, startS: 1700 } } : {}), seed: 7000 + i, race: i % 4 === 1, from: [-12, 25, 0, 400][i % 4], wild: i % 8 < 4 ? 1 : 0.1 });
// Standing at the start of a hill climb, and just short of it
for (const [i, from] of [-4, -9.95, -10.05, -60].entries()) WAYS.push({ track: "hilly", climb: { finishS: 2100, endS: 2500, startS: 6000 }, seed: 8000 + i, race: false, from, wild: 0.02 });

/** Each step's way along the lap and time, which `tests/driven_car_test.cpp` makes too */
function timed(way: Way) {
  const track = circuit(way.track, way.climb);
  const L = track.totalLengthM;
  const wrap = (s: number) => ((s % L) + L) % L;
  const sim = new F12026CarSim(track, null, VW_SCIROCCO_SIM_PROFILE);
  const own = sim as unknown as Timing;
  // `resetToStartGrid` at a place of our own
  const at = wrap(way.from);
  const grid = track.spawnGrid;
  const slot = { slot: 1, s: at, lateral: 0, position: track.getSampleAtDistance(at).position.toArray(), yawRad: 0, forward: [0, 0, 1] };
  (track as unknown as { spawnGrid: unknown }).spawnGrid = [slot];
  sim.resetToStartGrid(false, 0, undefined, way.race);
  (track as unknown as { spawnGrid: unknown }).spawnGrid = grid;
  const t = sim.telemetry;
  const started = own.s;
  seed = way.seed;
  const hash = new Hash();
  let cuts = 0;
  let last = 0;
  for (let k = 0; k < 6000; k++) {
    const dt = 0.002 * (1 + Math.floor(chance() * 40));
    const speed = 30 + 60 * chance() - (chance() < 0.02 ? 100 : 0);
    const jumps = chance() / way.wild;
    const jump = jumps < 0.004 ? 1500 * (chance() - 0.5) : jumps < 0.006 ? 180 : jumps < 0.008 ? -180 : 0;
    const off = chance() < 0.0005 * way.wild;
    own.simTimeMs += dt * 1000;
    own.s = wrap(own.s + speed * dt + jump);
    sim.vehicle.velocity.set(0, 0, k % 7 === 3 ? 0.1 : speed);
    sim.vehicle.quaternion.identity();
    own.updateTiming(dt);
    // As `updateTelemetry` does it
    const kmh = Math.max(0, sim.vxMs * 3.6);
    if (kmh > t.topSpeedThisLapKmh) t.topSpeedThisLapKmh = kmh;
    if (off) own.lapValid = false;
    t.lapInvalid = !own.lapValid;
    t.outLap = own.lineCrossingStartsLap;
    t.currentLapTimeMs = Math.max(0, own.simTimeMs - own.lapStartMs);
    for (const y of [t.lapCount, t.currentLapTimeMs, orNothing(t.lastLapTimeMs), orNothing(t.bestLapTimeMs), Number(t.lastLapValid ?? true), Number(t.lapInvalid), Number(t.outLap), ...t.sectorTimesMs, ...t.bestSectorTimesMs.map(orNothing), t.topSpeedThisLapKmh]) hash.add(y);
    if (t.lapCount !== last && t.lastLapValid === false) cuts++;
    last = t.lapCount;
  }
  console.error(`way ${way.seed}: from ${started.toFixed(1)}, lap ${t.lapCount}, best ${t.bestLapTimeMs?.toFixed(0)}, ${cuts} laps that don't count`);
  return { ...way, started, hash: hash.text };
}

// ---- Braking guides

/** Without a car, that of a Formula 1 car */
function guide(track: keyof typeof TRACKS, car: string | null, line: RacingLineId, count?: number) {
  const { samples } = circuit(track, undefined, count);
  const made = car ? brakingGuideFor(samples, car, CARS[car].speedProfile!, line) : circuitBrakingGuide(samples, line);
  const hash = new Hash();
  for (const values of [made.speedMs, made.brakeEnvelopeMs, made.segLenM!, made.brakingZone]) for (let i = 0; i < values.length; i++) hash.add(values[i]);
  return { track, ...(car ? { car } : {}), ...(count ? { samples: count } : {}), line, hash: hash.text };
}

// The Test Pad's made-up model's ground, read once as the game reads a circuit's model
let padModelGround: TrackColliderQuery | null = null;
/** And its walls, its drawn rail among them, as `trackColliders` reads them (the Test Pad has no pit lane) */
const PAD_BARRIERS = ["Pad_Armco"];
let padModelWalls: TrackWallQuery | null = null;
function padGround(): TrackColliderQuery {
  if (!padModelGround) throw new Error("the pad's model isn't loaded");
  return padModelGround;
}
void (async () => {
{
  const glb = readFileSync(path.join(ROOT, "native/tests/pad_model.glb"));
  const root = (await new GLTFLoader().parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "")).scene;
  root.name = "CircuitTrack";
  root.updateMatrixWorld(true);
  circuit("pad");
  padModelGround = TrackColliderQuery.fromTrackRoot(root, getActiveSurfaceTable(), { conformSurfaces: true });
  padModelWalls = TrackWallQuery.fromTrackRoot(root, PAD_BARRIERS, roadFacing, pitLaneWallExcluder(getActiveTrackData(1200).pitLane));
  console.error(`the pad's model: ${padModelWalls.segmentCount} wall faces`);
}

for (const k of new Set(DRIVES.flatMap((d) => (d.pits === undefined ? [] : [d.pits])))) {
  const glb = readFileSync(path.join(ROOT, `native/tests/pit_models/model_${k}.glb`));
  const loader = new GLTFLoader();
  const root = (await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "")).scene;
  root.name = "CircuitTrack";
  root.updateMatrixWorld(true);
  pitRoots.set(k, root);
}

// The autopilot's edges on the pad's model, as a car there reads them (every value, to the bit)
const edgesOn = (ground: TrackColliderQuery, what: string) => {
  const sim = new F12026CarSim(circuit("padModel"), null, CARS["vw-scirocco-gtx"]);
  (sim as unknown as { collider: TrackColliderQuery }).collider = ground;
  const e = (sim as unknown as { autopilotEdges(): { neg: Float32Array; pos: Float32Array; negOut: Float32Array; posOut: Float32Array } }).autopilotEdges();
  const list = (a: Float32Array) => Array.from(a);
  console.error(`${what} edges: ${e.pos.filter((x) => x < 6.99).length} pieces narrowed on the right, ${e.neg.filter((x) => x < 6.99).length} on the left, kerbs past the width ${e.posOut.filter((x) => x > 0).length} + ${e.negOut.filter((x) => x > 0).length}`);
  return { left: list(e.neg), right: list(e.pos), leftKerb: list(e.negOut), rightKerb: list(e.posOut) };
};
/**
 * What the own driver learns of its corners from made-up passes, mostly with the tyres near their limit, where a drive
 * would nearly always take the largest step. Each stretch of the lap has its own use of the tyres, turn, slide and
 * mishaps, drawn by chance as `tests/driven_car_test.cpp` draws them; what it has learnt is told after every lap
 */
const STRETCH = 60;
const PLANNED = 40;
function lessons(car: string, track: keyof typeof TRACKS, startSeed: number) {
  const sim = new F12026CarSim(circuit(track), null, CARS[car]);
  const learner = sim as unknown as { ownLearning(): { apply: Int16Array; gain: Float32Array }; ownLearnPlaced: boolean; ownCornerGains(): { gain: number[]; passes: number[] }; ownLearnObserve(...of: unknown[]): void };
  const length = getActiveTrackData().totalLengthM;
  const prof = new Float32Array(64).fill(PLANNED);
  seed = startSeed;
  const random = chance;
  const of = (low: number, high: number) => low + random() * (high - low);
  const laps = [];
  const wheel = { circleFraction: 0, fz: 1 };
  const seen = { yaw: 0, wetness: 0, off: false };
  Object.defineProperty(sim, "vehicle", { value: { get wetness() { return seen.wetness; }, wheels: [wheel, wheel, wheel, wheel] } });
  Object.defineProperty(sim, "telemetry", { value: { get offTrack() { return seen.off; } } });
  Object.defineProperty(sim, "bodyYawRate", { value: () => seen.yaw });
  const sample = getActiveTrackData().getSampleAtDistance(0);
  for (let lap = 0; lap < 14; lap++) {
    for (let from = 0; from < length; from += STRETCH) {
      const use = random() < 0.04 ? of(0.2, 1.2) : of(0.94, 0.985);
      const pace = random() < 0.1 ? of(0.75, 1.15) : of(0.97, 1.03);
      const quick = random() < 0.06 ? of(0.95, 1.07) : of(0.98, 1.02);
      const yaw = random() < 0.1 ? of(0, 0.2) : of(0.2, 0.3);
      const slide = random() < 0.06 ? of(0, 0.2) : of(0.02, 0.08);
      const away = random() < 0.1 ? of(1, 2.7) : of(0, 1.3);
      const off = random() < 0.004;
      const wet = random() < 0.02;
      if (random() < 0.02) learner.ownLearnPlaced = true;
      const step = random() < 0.2 ? 1 / 100 : 1 / 400;
      wheel.circleFraction = use;
      seen.off = off;
      seen.wetness = wet ? 0.06 : 0.04;
      for (let s = from; s < Math.min(length, from + STRETCH); s += 0.5) {
        const share = (s - from) / STRETCH;
        const limit = PLANNED * pace;
        const speed = limit * quick;
        seen.yaw = yaw * (1 - 0.25 * share);
        learner.ownLearnObserve(s, speed, step, prof, limit, away * share, -slide * share, false, 0, sample);
      }
    }
    const { apply, gain } = learner.ownLearning();
    const shares = new Hash();
    for (const c of apply) shares.add(c >= 0 ? gain[c] : 1);
    laps.push({ ...learner.ownCornerGains(), shares: shares.text });
  }
  return { car, track, seed: startSeed, laps };
}

const PARTS = 10;
// The short ones first: they show most mistakes
DRIVES.sort((a, b) => a.seconds - b.seconds);
// The GT3 cars' come after them all, so that the others keep their force's settings
if (!process.env.CAR) DRIVES.push(...raceDrives([AMG, LC]).sort((a, b) => a.seconds - b.seconds), ...[...raceDrives([LMDH]), ...hybridDrives()].sort((a, b) => a.seconds - b.seconds), ...[...raceDrives([F1]), ...formulaDrives()].sort((a, b) => a.seconds - b.seconds), ...[...raceDrives([F26]), ...drivesOf2026()].sort((a, b) => a.seconds - b.seconds));
// For trying some out
if (process.env.ONLY) {
  DRIVES.filter((d) => new RegExp(process.env.ONLY!).test(d.name)).forEach((d) => run(d, 0));
  return;
}
type Driven = [number, ReturnType<typeof run>][];
const part = (k: number): Driven => DRIVES.flatMap((d, i) => (i % PARTS === k ? [[i, run(d, i)] as [number, ReturnType<typeof run>]] : []));
if (process.env.PART) {
  process.stdout.write(JSON.stringify(part(Number(process.env.PART))));
  return;
}
const shared = Array.from({ length: PARTS }, (_, k) => new Promise<Driven>((done, failed) => {
  const child = spawn(process.execPath, [...process.execArgv, ...process.argv.slice(1)], { env: { ...process.env, PART: String(k) }, stdio: ["ignore", "pipe", "inherit"] });
  const text: Buffer[] = [];
  child.stdout.on("data", (some: Buffer) => text.push(some));
  child.on("close", (code) => (code === 0 ? done(JSON.parse(Buffer.concat(text).toString())) : failed(new Error(`part ${k} ended with ${code}`))));
}));
const padEdges = edgesOn(padGround(), "pad model's");
if (process.env.EDGES_ONLY) process.exit(0);

const drives = (await Promise.all(shared)).flat().sort((a, b) => a[0] - b[0]).map(([, drive]) => drive);
const names = drives[0].names;
console.log(JSON.stringify({
  ...(process.env.CAR ? { ownModel: path.resolve(process.env.CAR), ownBase: CARS.own.model } : {}), chunk: CHUNK, names, padEdges, padBarriers: PAD_BARRIERS, rimPerSteer: RIM_PER_STEER, rimLock: RIM_LOCK, cars: { odd: { ...ODD, tables: { startFuelKg: 22, revLightsRpm: revRangeFor(SHIFT_CAR), garage: garageTables(SHIFT_CAR) } } }, drives: drives.map(({ names: _, ...d }) => d), ways: WAYS.map(timed),
  lessons: [lessons(R33, "hilly", 11), lessons(R33, "pad", 12), lessons(R32, "hilly", 13), lessons("vw-scirocco-gtx", "hilly", 14)],
  guides: (["pad", "hilly"] as const).flatMap((track) => [...Object.keys(CARS), null].flatMap((car) => (["f1", "gt3", "road"] as const).map((line) => guide(track, car, line)))).concat((["pad", "hilly"] as const).flatMap((track) => [100, 180, 250].flatMap((count) => [...Object.keys(CARS), null].map((car) => guide(track, car, "gt3", count))))),
}));
})();
