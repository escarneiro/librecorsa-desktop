/**
 * The web version's computer drivers, for tests/computer_drivers_test.cpp:
 * - its cars on their own autopilot with what a race field sets on it (skill, a table of target speeds, a speed cap, room
 *   for others, a firmer hand, waiting for the start) and the lighter physics of a field's cars, on the Test Pad and on
 *   its made-up model;
 * - what makes a driver: skill, dice, the corners of a lap, target speeds, hands and learning, on made-up numbers;
 * - its judgements about other cars (`ai-racecraft.ts`), on numbers by chance;
 * - its field (`AiOpponentField`) in races, with the player's car or without.
 *
 * The races are shared out among some processes of the tool (`PART=`).
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/computer-drivers-reference.ts > native/tests/computer_drivers_reference.json
 */
import { spawn } from "node:child_process";
import { readFileSync } from "node:fs";
import { Quaternion, Vector3 } from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { AMG_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/AmgGt3Sim";
import { LC_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/LcGt3Sim";
import { LC_LMDH_SIM_PROFILE } from "../../src/lib/sim/proto/LcLmdhSim";
import { LC25_SIM_PROFILE } from "../../src/lib/sim/f12025-car/Lc25Sim";
import { LC26_SIM_PROFILE } from "../../src/lib/sim/f12026-car/Lc26Sim";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { type CarSimProfile, F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { pitLaneWallExcluder, TrackColliderQuery, TrackWallQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { AiCarControl, aiControlTraits } from "../../src/lib/sim/ai-car-control";
import { AI_DRIVERS, AI_RESERVE_DRIVERS } from "../../src/lib/sim/ai-drivers";
import { CoolDown } from "../../src/lib/sim/cool-down";
import { type AiGridOrder, type PlayerGridSlot, RACE_AGGRESSION_OFFSET, type RaceAggression } from "../../src/lib/sim/race-setup";
import type { RaceIncidents } from "../../src/lib/sim/race-incidents";
import { applySpeedLimiter, JumpStartWatch, launchWindow, ReactionWatch, rollingFormationStep, rollingSpeedGauge, rollingStartLimitMs, RollingStartSpeedWatch } from "../../src/lib/sim/race-start";
import { AiSectionLearner } from "../../src/lib/sim/ai-learning";
import { AiOpponentField, DEFAULT_RACECRAFT, followCapMs } from "../../src/lib/sim/ai-opponents";
import * as craft from "../../src/lib/sim/ai-racecraft";
import { aiSkillModifiers, buildTargetSpeedProfile, cornerSections, decelEnvelope, gaussian, hashString, inSection, seededRng } from "../../src/lib/sim/ai-tuning";
import { blueFlagYieldTarget } from "../../src/lib/sim/blue-flags";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { LappedGhosts } from "../../src/lib/sim/lapped-ghost";
import { ClearHold } from "../../src/lib/sim/contact-guard";
import { ghostsOpeningLap, inOpeningLapGhost } from "../../src/lib/sim/mp-contact";
import { RoomAiDrivers, type RoomAiFrame } from "../../src/lib/sim/room-ai";
import { TrackEnvironment, peerWakeEmitters } from "../../src/lib/sim/track-environment";
import { DEFAULT_SESSION_CONDITIONS } from "../../src/lib/sim/weather";
import { FUEL_LOAD } from "../../src/lib/sim/car-setup";
import { plannedStopLaps } from "../../src/lib/sim/pit/ai-pit";
import { leadInLaps, raceFuelLaps, raceFuelNeedKg, raceStartFuel } from "../../src/lib/sim/race-fuel";
import { poseFromReplayCar } from "../../src/lib/sim/replay-buffer";
import { roadFacing } from "../../src/lib/sim/track-colliders";
import type { WeatherPresetId } from "../../src/lib/sim/weather";
import { getActiveSurfaceTable, getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import type { ControlInputs } from "../../src/types/f1";

const CHUNK = 250;
const PARTS = 10;
const DT = 0.002;
const CARS: Record<string, CarSimProfile> = { "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE, "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE, "nissan-r32-jtcc": NISSAN_R32_SIM_PROFILE, "amg-gt3": AMG_GT3_SIM_PROFILE, "lc-gt3": LC_GT3_SIM_PROFILE, "lc-lmdh": LC_LMDH_SIM_PROFILE, lc25: LC25_SIM_PROFILE, lc26: LC26_SIM_PROFILE };
const [VW, R33, R32, AMG, LC, LMDH, F25, F26] = Object.keys(CARS);
const EMPTY = { throttle: 0, brake: 0, analogSteer: 0, steerLeft: 0, steerRight: 0, clutch: 0, clutchBound: false } as unknown as ControlInputs;

// As `Hash` in tests/computer_drivers_test.cpp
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

function lookAt(sim: F12026CarSim, hash: Hash): void {
  const v = sim.vehicle;
  for (const of of ["position", "velocity", "angularVelocity"] as const) for (const axis of ["x", "y", "z"] as const) hash.add(v[of][axis]);
  for (const axis of ["x", "y", "z", "w"] as const) hash.add(v.quaternion[axis]);
  for (const w of v.wheels) for (const name of ["omega", "fz", "surfaceTempC"] as const) hash.add(w[name]);
  for (const w of v.wheels) hash.add(w.brakeDisc.surfaceTempC);
  for (const y of [v.gear, v.engineOmega, sim.sMeters, sim.lateralOffsetM, sim.vxMs, sim.vyMs, sim.yawRateRadS, sim.steerAngleNorm, sim.telemetry.currentLapTimeMs, Number(sim.telemetry.offTrack)]) hash.add(y);
  if (CARS[sim.vehicleId].hasErs) for (const y of [v.ersEnergyJ, v.drsBlend, Number((sim as unknown as { overtakeInUse: boolean }).overtakeInUse)]) hash.add(y);
}

// --- The Test Pad's made-up model (pad-model.ts). Its lines swing out onto its kerbs: from, to (m), how far to the right (m)

const SWINGS = [[380, 480, -9], [790, 860, -7], [900, 1300, -6.5], [1420, 1620, 7.5]];

/** `tallKerbs`: the model's, where the circuit says how tall its kerbs may stand, so that cars keep off the tallest */
type Where = "pad" | "padModel" | "tallKerbs" | "narrow" | "pits" | "padModelPits";
/** Whose pit lane, of those made up for driving (pit_road_reference.json): right of the lap, and left of it */
const LANES: Partial<Record<Where, number>> = { pits: 10, padModelPits: 11 };
/** Its road from here to there (m), and how wide (m) */
const NARROWS = [[0, 1800, 12.4], [380, 1650, 9], [700, 960, 5.8]];
const RAW = readFileSync("test-content/tracks/test_pad/track_data.json", "utf8");
const grounds: Partial<Record<Where, TrackColliderQuery>> = {};
let padWalls: TrackWallQuery;
const PAD_BARRIERS = ["Pad_Armco"];
function circuit(where: Where) {
  const raw = JSON.parse(RAW);
  if (where === "narrow") for (const [from, to, width] of NARROWS) for (const p of raw.samples) if (p.s >= from && p.s < to) p.w = width;
  if (where in LANES) raw.pitLane = (JSON.parse(readFileSync("native/tests/pit_road_reference.json", "utf8")) as { circuits: { pitLane: unknown }[] }).circuits[LANES[where]!].pitLane;
  if (where === "padModel" || where === "tallKerbs" || where === "padModelPits")
    for (const p of raw.samples) {
      const swing = SWINGS.find(([from, to]) => p.s > from && p.s < to);
      if (swing) for (const key of ["ro", "roGt3", "roRoad"]) if (key === "ro" || key in p) p[key] = swing[2] * Math.sin((Math.PI * (p.s - swing[0])) / (swing[1] - swing[0]));
    }
  if (where === "tallKerbs") raw.metadata.surfaceTable = { kerb: { maxRiseM: 0.2 } };
  setActiveTrack("test_pad", raw as RawTrackJson);
  return getActiveTrackData();
}
function putOn(sim: F12026CarSim, where: Where): void {
  const ground = grounds[where];
  if (!ground) return;
  sim.vehicle.setGround(ground);
  sim.vehicle.setWalls(padWalls);
  Object.assign(sim, { walls: padWalls, collider: ground });
}

/** A copy of a car, made to measure its fuel, drives on the same model */
function onOwnGround(sim: F12026CarSim, where: Where): void {
  const made = sim.createAiPeerCar.bind(sim);
  sim.createAiPeerCar = () => {
    const peer = made();
    putOn(peer, where);
    return peer;
  };
}

/** What a lap at a race's fastest pace burns, on rails */
function fuelLaps() {
  const out = [];
  for (const where of ["pad", "padModel", "tallKerbs", "narrow"] as const)
    for (const [car, profile] of Object.entries(CARS)) {
      const track = circuit(where);
      const sim = new F12026CarSim(track, null, profile);
      putOn(sim, where);
      onOwnGround(sim, where);
      const field = new AiOpponentField(track, sim, [AI_DRIVERS[0]], undefined, { spectate: true, peers: [sim], classId: "gt3", seed: 1, skill: 90, damage: "off", gridOrder: "pace" });
      out.push({ car, where, lap: (field as unknown as { raceFuelLapOf(sim: F12026CarSim): unknown }).raceFuelLapOf(sim) });
    }
  const lap = { kgPerLap: 1.7, lapS: 41.3, tankKg: 60 };
  const loads = [];
  const tank = FUEL_LOAD["vw-scirocco-gtx"];
  for (const needKg of [0, 3, 20.5, 55, 90, 300]) for (const ownOffset of [false, true]) for (const change of [0, -4, 6.5, 80, NaN]) loads.push([needKg, Number(ownOffset), change, ...Object.values(raceStartFuel({ needKg, ownOffset }, change, tank)).map(Number)]);
  return {
    laps: out,
    counts: [[5, undefined, 41.3], [0, undefined, 41.3], [5, 10, 41.3], [5, 10, 600], [5, 10, 0], [5, 15, 100.5]].map(([laps, minutes, s]) => [laps, minutes ?? null, s, raceFuelLaps(laps!, minutes, s!)]),
    leads: [[0, 1800], [1790, 1800], [900, 1800], [900.5, 1800], [-10, 1800], [5, 0]].map(([s, length]) => [s, length, leadInLaps(s, length)]),
    needs: [[1, 0], [5, 0.02], [0, 0], [-2, -1], [30, 0.3]].map(([laps, lead]) => [laps, lead, raceFuelNeedKg(lap, laps, lead)]),
    lap, loads,
  };
}

/** How many laps a race over a time is taken to have, and how many stops it then asks for */
function stopsAsked() {
  const out = [];
  for (const where of ["pits", "padModelPits"] as const)
    for (const [car, profile] of Object.entries(CARS)) {
      const track = circuit(where);
      const sim = new F12026CarSim(track, null, profile);
      putOn(sim, where);
      const field = new AiOpponentField(track, sim, [AI_DRIVERS[0]], undefined, { spectate: true, peers: [sim], classId: "gt3", seed: 1, skill: 90, damage: "off", gridOrder: "pace" });
      for (const minutes of [10, 15, 20, 30, 45, 60])
        for (const stops of [1, 3]) {
          field.raceMinutes = minutes;
          // As `startAiRace` in race-setup.ts
          field.pitStopsRequired = Math.min(stops, Math.floor(minutes / 10));
          field.startRace(true);
          out.push([car, where, minutes, stops, field.raceLaps, field.pitStopsRequired]);
        }
    }
  return out;
}

// --- One car and what a field sets on its autopilot

type Dial = "pace" | "skill" | "gain" | "cap" | "offset";
interface Dialled {
  name: string;
  car: string;
  where: Where;
  seconds: number;
  /** Metres along the lap, right of the middle, m/s; none: from the grid */
  at?: [number, number, number];
  heavy?: boolean;
  water?: number;
  wetness?: number;
  /** Target speeds: its own times this, with a bend of 3% round the lap */
  speeds?: number;
  /** [from (s), value]; null: no cap */
  dials: Partial<Record<Dial, [number, number | null][]>>;
}
/** To kick down out of a corner: held at a speed, eased off without brakes to another, then let go (m/s) */
const EASED: [string, number, number][] = [[VW, 25, 18], [VW, 35, 25], [VW, 35, 22], [R33, 35, 28], [R33, 40, 30], [R33, 40, 27], [R33, 30, 20], [VW, 30, 26], [R32, 30, 20]];
const DIALLED: Dialled[] = [
  { name: "the best driver", car: R33, where: "pad", seconds: 70, dials: { skill: [[0, 100]], pace: [[0, 0.96]] } },
  { name: "a good one, in the Scirocco", car: VW, where: "pad", seconds: 70, dials: { skill: [[0, 85]], pace: [[0, 0.95]] } },
  { name: "the best, on the kerbs of a model", car: R32, where: "padModel", seconds: 90, at: [40, 0, 30], dials: { skill: [[0, 95]], pace: [[0, 0.95]] } },
  { name: "and off those too tall", car: R32, where: "tallKerbs", seconds: 90, at: [40, 0, 30], dials: { skill: [[0, 95]], pace: [[0, 0.95]] } },
  { name: "at full weight of physics", car: R32, where: "padModel", seconds: 30, heavy: true, at: [40, 0, 30], dials: { skill: [[0, 95]], pace: [[0, 0.95]] } },
  { name: "with target speeds and a firmer hand", car: R33, where: "padModel", seconds: 60, at: [20, 0, 30], speeds: 0.97, dials: { skill: [[0, 90]], pace: [[0, 0.95]], gain: [[0, 1.15], [30, 0.8]] } },
  { name: "with target speeds, by its brakes", car: VW, where: "padModel", seconds: 50, at: [20, 0, 30], speeds: 1.05, dials: { skill: [[0, 100]], pace: [[0, 1]], gain: [[0, 0.85]] } },
  { name: "making room, to the walls and back", car: R32, where: "padModel", seconds: 80, at: [40, 0, 30], dials: { skill: [[0, 80]], pace: [[0, 0.85]], offset: [[0, 0], [3, 3], [9, 30], [18, -2], [30, -30], [45, 0.6], [60, -0.4]] } },
  { name: "making room without a model", car: R33, where: "pad", seconds: 60, at: [40, 0, 30], dials: { skill: [[0, 80]], pace: [[0, 0.85]], offset: [[0, 2], [15, 30], [30, -30], [45, 0]] } },
  { name: "held back behind others", car: R33, where: "pad", seconds: 60, at: [40, 0, 30], dials: { skill: [[0, 90]], pace: [[0, 0.95]], cap: [[0, null], [6, 25], [14, null], [20, 12], [26, 40], [40, 3], [46, null]] } },
  ...EASED.map(([car, held, cap]): Dialled => ({ name: `eased off from ${held} to ${cap} m/s, then let go, ${car}`, car, where: "pad", seconds: (held - cap) / 1 + 7, at: [1560, 0, held], dials: { skill: [[0, 95]], pace: [[0, 1]], cap: [...Array.from({ length: Math.ceil((held - cap) * 10) }, (_, i): [number, number] => [1.5 + i * 0.1, Math.max(cap, held - i * 0.1)]), [3 + held - cap, null]] } })),
  { name: "waiting for the start", car: VW, where: "pad", seconds: 16, dials: { skill: [[0, 95]], pace: [[0, 0.95]], cap: [[0, 0], [3, null]] } },
  { name: "waiting for the start in the rain", car: R33, where: "pad", seconds: 16, water: 0.8, wetness: 0.8, dials: { skill: [[0, 95]], pace: [[0, 0.8]], cap: [[0, 0.1], [2.5, null]] } },
  { name: "waiting, four-wheel drive", car: R32, where: "pad", seconds: 16, dials: { skill: [[0, 95]], pace: [[0, 0.95]], cap: [[0, 0.05], [2, null]] } },
  { name: "the best on a damp road", car: R32, where: "pad", seconds: 40, at: [40, 0, 30], water: 0.05, wetness: 0.12, dials: { skill: [[0, 100]], pace: [[0, 0.9]] } },
  { name: "and on a wetter one", car: R32, where: "pad", seconds: 40, at: [40, 0, 30], water: 0.1, wetness: 0.18, dials: { skill: [[0, 100]], pace: [[0, 0.8]] } },
];

function dialled(d: Dialled) {
  const track = circuit(d.where);
  const sim = new F12026CarSim(track, null, CARS[d.car], { aiLite: !d.heavy });
  putOn(sim, d.where);
  sim.assistPreset = "pro";
  sim.autoGearbox = true;
  sim.autoClutch = true;
  sim.aiAutopilot = true;
  sim.aiSelfRecovery = false;
  sim.aiKickdown = true;
  sim.setSimRealism({ tyreWearScale: 1, thermalGripScale: 1, wetSeverity: 1, fuelUse: true, coldGarageStart: true });
  sim.vehicle.waterMm = d.water ?? 0;
  sim.vehicle.wetness = d.wetness ?? 0;
  sim.resetToStartGrid(false);
  if (d.at) sim.teleportToDistance(d.at[0], d.at[2], d.at[1]);
  if (d.speeds) sim.aiTargetSpeedMs = Float64Array.from(sim.aiBaseSpeedProfile()!, (v, i) => v * d.speeds! * (1 + 0.03 * Math.sin(i / 90)));
  const set: Record<Dial, (y: number) => void> = { pace: (y) => (sim.aiPaceScale = y), skill: (y) => (sim.aiSkill = y), gain: (y) => (sim.aiSteerGain = y), cap: (y) => (sim.aiSpeedCapMs = y), offset: (y) => (sim.aiLineBiasM = y) };
  const left = Object.entries(d.dials).map(([dial, points]) => ({ dial: dial as Dial, points: [...points!] }));
  const hash = new Hash();
  const hashes: string[] = [];
  const seen = { kicks: 0, wide: -99, off: 0, away: 0 };
  const v = sim.vehicle as unknown as { requestShift(gear: number): unknown; aiKickdown: boolean; kickdownWanted(a: unknown): boolean };
  const wanted = v.kickdownWanted.bind(sim.vehicle);
  v.kickdownWanted = (a) => {
    const yes = wanted(a);
    if (yes) seen.kicks++;
    return yes;
  };
  for (let k = 0; k * DT < d.seconds; k++) {
    for (const { dial, points } of left) while (points.length && points[0][0] <= k * DT) set[dial](points.shift()![1] ?? Infinity);
    sim.step(DT, EMPTY);
    lookAt(sim, hash);
    hash.add(sim.aiOwnTargetAt(sim.sMeters));
    seen.wide = Math.max(seen.wide, Math.abs(sim.aiOwnTargetAt(sim.sMeters)) - track.getSampleAtDistance(sim.sMeters).width / 2);
    if (sim.telemetry.offTrack) seen.off++;
    seen.away = Math.max(seen.away, Math.abs(sim.lateralOffsetM - sim.aiOwnTargetAt(sim.sMeters)));
    if ((k + 1) % CHUNK === 0) hashes.push(hash.text);
  }
  console.error(`${d.name}: lap ${sim.telemetry.lapCount}, best ${sim.telemetry.bestLapTimeMs?.toFixed(0)}; kicks ${seen.kicks}, aims ${seen.wide.toFixed(2)} m past the road, off ${(seen.off * DT).toFixed(1)} s, up to ${seen.away.toFixed(1)} m from its aim; ends at ${sim.sMeters.toFixed(0)} m, ${(sim.vxMs * 3.6).toFixed(0)} km/h`);
  return { ...d, hashes };
}

// --- What makes a driver, on made-up numbers

/** The Test Pad with its corners' numbers changed, and hills */
const LAPS = ["as it is", "without corners", "one corner", "over the line", "hills"] as const;
type LapKind = (typeof LAPS)[number];
function lapOf(kind: LapKind) {
  const raw = JSON.parse(RAW);
  for (const [i, p] of raw.samples.entries()) {
    if (kind === "without corners" || (kind === "one corner" && p.turn !== 3)) p.turn = 0;
    if (kind === "over the line") p.turn = i < 6 || i > 350 ? 9 : p.turn === 5 ? 2 : p.turn;
    if (kind === "hills") p.p[1] = 5 * Math.sin((2 * Math.PI * 7 * i) / raw.samples.length);
  }
  setActiveTrack("test_pad", raw as RawTrackJson);
  return getActiveTrackData();
}

function laps(kind: LapKind) {
  const track = lapOf(kind);
  const L = track.totalLengthM;
  const sections = cornerSections(track);
  const base = Float32Array.from({ length: 371 }, (_, i) => 42 + 24 * Math.sin(i / 17) + 9 * Math.sin(i / 5));
  const env = decelEnvelope(base, L);
  const seen: string[] = [];
  for (const [margin, apex] of [[0, 1], [0.1, 1.02], [0.95, 0.96], [-0.2, 1.06]]) {
    const hash = new Hash();
    for (const y of buildTargetSpeedProfile(base, track, (s) => ({ brakeMargin: margin + 0.05 * Math.sin(s / 90), apexScale: apex, bumpCaution: 0.2 }), env)) hash.add(y);
    seen.push(hash.text);
  }
  return {
    lap: kind,
    sections: sections.map((c) => [c.fromM, c.toM]),
    in: Array.from({ length: 40 }, (_, i) => i * 53.7 - 150).map((s) => sections.map((c) => inSection(s, c.fromM, c.toM, L))),
    braking: [...env],
    targets: seen,
  };
}

/** Hands with a car that slides, stops and turns by chance */
function hands(seed: number, skill: number) {
  const rng = seededRng(seed);
  const traits = aiControlTraits(skill, rng());
  const ctl = new AiCarControl(traits.reactionS, traits.catchSlipRad);
  const car = { vxMs: 40, vyMs: 0, yawRateRadS: 0, roadYawRateRadS: 0, headingErrRad: 0, lateralM: 0, steer: 0, throttle: 0, brake: 0 };
  const hash = new Hash();
  const modes: Record<string, number> = {};
  const names = ["racing", "startled", "spinning", "stopped", "rejoining", "retired"];
  let marshals = 0;
  for (let k = 0; k < 40000; k++) {
    if (k % 40 === 0) {
      const wild = rng();
      car.vxMs = rng() < 0.4 ? rng() * 9 - 2 : 60 * rng() - (wild > 0.95 ? 40 : 0);
      car.vyMs = (rng() - 0.5) * (wild > 0.8 ? 40 : 4);
      car.yawRateRadS = (rng() - 0.5) * (wild > 0.7 ? 5 : 0.5);
      car.roadYawRateRadS = (rng() - 0.5) * 0.4;
      car.headingErrRad = (rng() - 0.5) * (wild > 0.6 ? 6.2 : 0.8);
      car.lateralM = (rng() - 0.5) * 12;
      car.steer = rng() - 0.5;
      car.throttle = rng();
      car.brake = rng();
      const what = rng();
      if (what < 0.25) ctl.knock(car, rng() < 0.3);
      else if (what < 0.29) ctl.stall();
      else if (what > 0.9995) ctl.retire();
    }
    if (ctl.needsMarshal && k % 600 === 0) {
      ctl.marshalled();
      marshals++;
    }
    const out = ctl.update(0.02, car, rng() < 0.7);
    modes[ctl.mode] = (modes[ctl.mode] ?? 0) + 1;
    for (const y of [names.indexOf(ctl.mode), Number(out.autopilot), Number(ctl.needsMarshal)]) hash.add(y);
    if (out.autopilot) hash.add(out.speedCapMs);
    else for (const y of [out.inputs.throttle, out.inputs.brake, out.inputs.analogSteer ?? 0]) hash.add(y);
  }
  console.error(`hands ${seed}: ${JSON.stringify(modes)}, marshals ${marshals}`);
  return { seed, skill, hash: hash.text };
}

/** What a driver learns from corners driven by chance */
function learning(seed: number) {
  const track = lapOf("as it is");
  const L = track.totalLengthM;
  const rng = seededRng(seed);
  const learner = new AiSectionLearner(cornerSections(track), L);
  const hash = new Hash();
  let s = 700;
  let kind = 0;
  let judged = 0;
  for (let k = 0; k < 60000; k++) {
    if (k % 25 === 0) kind = rng();
    s = (s + 1 + 3 * rng()) % L;
    if (rng() < 0.0004) learner.interrupt();
    const bad = kind > 0.985;
    if (learner.observe({ s, offTrack: bad && rng() < 0.1, lineErrorM: rng() * (kind > 0.97 ? 3.2 : 0.99), maxSlip: rng() * (kind > 0.96 ? 1.2 : 0.99), lockup: bad && rng() < 0.1, trafficBiasM: (rng() - 0.5) * (kind < 0.01 ? 3 : 1), contact: kind < 0.005 })) judged++;
    if (k % 50 === 0) for (const at of [s, 100, 760, 1500]) for (const y of [learner.offsetsAt(at).brakeMargin, 1 + learner.offsetsAt(at).apex]) hash.add(y);
    if (k % 50 === 0) hash.add(judged);
  }
  console.error(`learning ${seed}: judged ${judged}, ${learner.snapshot().map((c) => `${c.brakeMargin.toFixed(3)}/${c.apex.toFixed(3)}`).join(" ")}`);
  return { seed, hash: hash.text };
}

// What a driver makes of others: each rule on numbers by chance, in the same order as in the test
type Roll = () => number;
const LEN = 5;
const WID = 1.95;
const RULES: Record<string, (rng: Roll, some: (from: number, to: number) => number, side: () => number, corner: () => number) => (number | boolean)[]> = {
  alongside: (rng, some) => [craft.overlapNow(rng() < 0.5, some(-7, 7), some(-5, 5), LEN, WID)],
  ownsCorner: (_, some, side) => [craft.ownsCorner(some(-6, 6), some(-4, 4), some(-4, 4), side(), LEN)],
  brakingDistance: (_, some) => [craft.brakingDistanceM(some(5, 80), some(5, 80), some(0, 20))],
  canPass: (_, some, __, corner) => [craft.passFeasible({ gapM: some(-2, 25), closingMs: some(-1, 12), speedMs: some(0, 70), distToCornerM: corner(), brakingZoneM: some(0, 150), brakeGainM: some(-5, 25), brakingShare: some(0.1, 0.9) })],
  crawls: (_, some) => [craft.isHazardSpeed(some(0, 30), some(0, 80))],
  blockedHalf: (_, some) => [craft.hazardHalfWidthM(some(-3.2, 3.2), LEN, WID)],
  wayPast: (rng, some) => {
    const n = Math.floor(rng() * 5);
    const cars = Array.from({ length: n }, () => ({ latM: some(-8, 8), halfM: some(0.9, 2.9) }));
    const way = craft.hazardGapLine(cars, some(2.5, 8), WID, some(-5, 5));
    return way ? [way.latM, way.roomM] : [-99];
  },
  travelled: (_, some) => [craft.travelM(some(-2, 60), some(-25, 10), some(0, 2))],
  attackSide: (_, some, side, corner) => [craft.chooseAttackSide({ roomLeftM: some(0, 8), roomRightM: some(0, 8), passSpacingM: some(2.3, 3), insideSign: side(), distToCornerM: corner(), brakingZoneM: some(0, 150), myLatM: some(-2, 2), aheadLatM: 0 })],
  coverAt: (rng, some, side) => [craft.chooseDefenseTarget({ lineLatM: some(-4, 4), myLatM: some(-4, 4), attackerLatM: some(-5, 5), halfRoadM: some(0.6, 8), insideSign: side(), defendReachM: DEFAULT_RACECRAFT.defendReachM, defendStrength: some(-0.1, 1.2), onStartLane: rng() < 0.3 })],
  canStillCover: (_, some) => [craft.canStartDefenseMove({ alreadyDefending: false, defendMoves: 0, brake: 0, anyAlongside: false, attackerGapM: some(0, 25), attackerClosingMs: some(-3, 20), carLenM: LEN, defendRoomS: DEFAULT_RACECRAFT.defendRoomS })],
  pressureFrom: (_, some) => [craft.pressureFactor(some(-1, 26), some(-4, 8))],
  slipUnder: (rng, some, side) => {
    const event = craft.rollPressureMistake({ dt: some(0, 60), nowS: some(0, 100), pressure: some(0, 1), consistency: some(0, 1.1), skill: some(0, 100), inCorner: rng() < 0.5, approachingCorner: rng() < 0.6, braking: rng() < 0.6, acceleratingExit: rng() < 0.6, speedMs: some(10, 60), highDownforce: false, insideSign: side(), rng });
    if (!event) return [-1];
    return [["lockup", "missed_apex", "exit_snap"].indexOf(event.kind), event.durationS, event.severity, event.cornerSide, ...[-0.1, 0.2, 0.5, 0.9, 1.2].flatMap((part) => {
      const now = craft.mistakeModifiersAt(event, event.startedAtS + part * event.durationS);
      return now.active ? [now.paceMult, now.latOffsetM] : [-1];
    })];
  },
  tightness: (_, some) => [craft.tightCorridorFactor({ halfWidthM: some(2, 8), curvatureAbs: some(0, 0.05), refSpeedMs: some(5, 50) })],
  startsCutBack: (_, some, side) => [craft.shouldStartSwitchback({ insideSign: side(), distToCornerM: some(5, 200), brakingZoneM: some(0, 80), cornerSpeedMs: some(20, 50), insideRoomM: some(0, 4), outsideRoomM: some(2, 8), passSpacingM: some(2.3, 3), aheadGapM: some(3, 25), carLenM: LEN, skill: some(40, 100), switchbackBias: some(0.4, 1.2) })],
  cutBack: (rng, some, side, corner) => {
    const to = craft.switchbackTarget({ phase: rng() < 0.7 ? "wide" : "cutback", insideSign: side(), halfRoadM: some(0.8, 8), aheadLatM: some(-5, 5), aheadGapM: some(0, 20), carLenM: LEN, passSpacingM: some(2.3, 3), inCorner: rng() < 0.3, distToCornerM: corner() });
    return [to.phase === "wide", to.targetLatM, to.paceMult];
  },
  followingSpeed: (rng, some) => {
    const ahead = { vxMs: some(-3, 80), telemetry: { longitudinalG: some(-2.5, 1) } } as unknown as Parameters<typeof followCapMs>[0];
    const gap = some(-3, 80);
    const dry = some(8, 34);
    return [followCapMs(ahead, gap, DEFAULT_RACECRAFT, rng() < 0.5 ? dry : dry * some(0.2, 1), dry, rng() < 0.5 ? 0 : some(-1, 6))];
  },
  giveWay: (_, some, side) => {
    const to = blueFlagYieldTarget({ lineLatM: some(-4, 4), halfRoadM: some(0.6, 8), insideSign: side(), myLatM: some(-4, 4), lapperLatM: some(-4, 4), gapM: some(5, 100), lapperSpeedMs: some(5, 70) });
    return [to.targetLatM, to.paceScale, Math.min(999, to.speedCapMs)];
  },
};
function rules(name: string, seed: number) {
  const rng = seededRng(seed);
  const some = (from: number, to: number) => from + (to - from) * rng();
  const side = () => Math.floor(rng() * 3) - 1;
  const corner = () => (rng() < 0.2 ? Infinity : 300 * rng());
  const hash = new Hash();
  const hashes: string[] = [];
  const seen = new Set<string>();
  for (let k = 1; k <= 20000; k++) {
    const out = RULES[name](rng, some, side, corner).map(Number);
    for (const y of out) hash.add(y);
    if (k <= 2000) seen.add(out.join());
    if (k % 1000 === 0) hashes.push(hash.text);
  }
  console.error(`${name}: ${seen.size} answers in 2000`);
  return [name, hashes];
}
/** Accidents, and how the field calms down after them */
function calming() {
  const calm = new craft.SessionCalmTracker();
  const rng = seededRng(9);
  return Array.from({ length: 60 }, (_, i) => {
    const weight = i % 3 ? 0 : 2 * rng() - 0.2;
    const seconds = i > 40 ? 150 : 40 * rng();
    calm.noteIncident(weight);
    calm.update(seconds);
    return [weight, seconds, calm.cautionBoost()];
  });
}

/** Everything of `race-start.ts` that has no car: on numbers by chance */
function starts() {
  const rng = seededRng(77);
  const within = (a: number, b: number) => a + (b - a) * rng();
  const revs = [undefined, "vw-scirocco-gtx", "nissan-r33-jgtc", "nissan-r32-jtcc"].map((id) => launchWindow(id, 7777));
  const limits = [undefined, 20, 30, 80, 120, 121].map((kmh) => rollingStartLimitMs(kmh));
  const stages = new Hash();
  const gauges = new Hash();
  for (let i = 0; i < 3000; i++) {
    const [toLine, speed, pace, before] = [within(-5, 120), within(-2, 30), within(0, 25), Math.floor(within(0, 5))];
    stages.add(rollingFormationStep(toLine, speed, pace, before).stageOrder);
    const gauge = rollingSpeedGauge(speed * 3.6, pace);
    gauges.add(["slow", "hold", "fast"].indexOf(gauge.zone));
    gauges.add(gauge.fillFraction);
  }
  const watched = new Hash();
  const [tooFast, reaction, jumps] = [new RollingStartSpeedWatch(), new ReactionWatch(), new JumpStartWatch()];
  for (let start = 0; start < 400; start++) {
    tooFast.reset();
    reaction.reset();
    jumps.reset();
    let speed = within(50, 75);
    let [throttle, clutch, s] = [within(0, 0.2), within(0.4, 1), within(0, 1000)];
    const [lights, green, byHand, to] = [within(0.2, 2), within(2, 5), rng() < 0.5, within(0.2, 3)];
    let position = 3;
    for (let t = 0; t < 7; t += 0.05) {
      speed += within(-4, 4.2);
      if (rng() < 0.03) throttle = within(0, 1);
      if (rng() < 0.03) clutch = within(0, 1);
      const moves = t > to && rng() < 0.4 ? within(0, 0.5) : 0;
      s = (s + moves) % 1000;
      if (rng() < 0.005) position--;
      tooFast.update(0.05, t < green, speed, 60 / 3.6, true);
      reaction.update(0.05, t < lights, byHand, throttle, clutch);
      jumps.update(0.05, t < green, moves / 0.05, position, s, 1000);
      for (const y of [tooFast.penaltyS, reaction.ms ?? -1, t < green ? 0 : jumps.penaltyS, jumps.jumped ? 1 : 0, jumps.big ? 1 : 0]) watched.add(y);
    }
  }
  return { revs, limits, stages: stages.text, gauges: gauges.text, watched: watched.text };
}

const makings = () => ({
  starts: starts(),
  rules: Object.keys(RULES).map((name, i) => rules(name, 100 + i)),
  calming: calming(),
  drivers: [...AI_DRIVERS, ...AI_RESERVE_DRIVERS].map((d) => [d.code, parseInt(d.teamColorHex.slice(1), 16), d.pace, d.aggression ?? 0, d.consistencyBias ?? 0]),
  skills: [-5, 0, 12.5, 35, 50, 69, 70, 85, 95, 100, 130].map((skill) => {
    const m = aiSkillModifiers(skill);
    return [skill, m.paceMult, m.brakeMarginAdd, m.apexMult, m.lapPaceSigma, m.cornerBrakeSigma, m.mistakesPerLap, m.spread, m.cautionAdd, m.defendMult];
  }),
  dice: [0, 1, 77, 0xffffffff, hashString("KIG"), hashString("a longer name")].map((seed) => {
    const rng = seededRng(seed);
    return [seed, rng(), rng(), gaussian(rng), gaussian(rng), rng()];
  }),
  laps: LAPS.map(laps),
  hands: ([[1, 0], [2, 50], [3, 95], [4, 100]] as const).map(([seed, skill]) => hands(seed, skill)),
  learning: [5, 6].map(learning),
});

// --- Races of the web's field

interface Racer {
  /** By its place among the drivers */
  driver: number;
  /** Metres along the lap, right of the middle, m/s; none: from the grid */
  at?: [number, number, number];
  /** Otherwise the race's */
  car?: string;
}
/** The player's car: on its autopilot, or steered along the road by `byHand` */
interface Player {
  car: string;
  /** None: from the grid */
  at?: [number, number, number];
  /** From when (s): metres right of the middle and m/s to drive by hand, or null for the autopilot */
  drives: [number, [number, number] | null][];
  /** What it hits breaks it, though that costs it nothing on the road */
  breaks?: boolean;
}
interface Race {
  name: string;
  car: string;
  where: Where;
  seconds: number;
  /** Frames a second */
  rate?: number;
  skill: number;
  seed: number;
  /** Which race of the field: each has other dice for damage */
  race?: number;
  weather?: WeatherPresetId;
  weatherSeed?: number;
  damage?: "off" | "reduced" | "full";
  racers: Racer[];
  player?: Player;
  /** At (s), which racer (the player last), turned (rad/s), and pushed along the road and across it to the right (m/s) */
  shoves?: [number, number, number, number, number][];
  /** At (s) everybody goes back by so many seconds */
  back?: [number, number][];
  /** A whole race, from the lights: over laps, or minutes. Otherwise nobody counts them */
  raced?: { /** Burning fuel, and what the player's garage adds to it (kg) */ fuel?: boolean; ownFuel?: number; laps?: number; minutes?: number; place?: PlayerGridSlot; order?: AiGridOrder; manners?: RaceAggression; /** The player's car can't go on, from then (s) */ out?: number; start?: Start; /** Required, and on two compounds */ stops?: number; two?: boolean; /** At (s) which tyres are worn by how much more */ worn?: [number, number, number][]; /** From when (s) it starts anew */ again?: number; /** After a qualifying: the player's best lap and the others' usual one (ms) */ qualified?: [number | null, number | null] };
}
/** How a race starts, where that isn't from a stand with the player's car stopped until the lights go out */
interface Start {
  rolling?: boolean;
  /** The player's limiter holds it to the formation's speed */
  limited?: boolean;
  /** At (s) the player's car is put elsewhere (m) */
  moved?: [number, number];
  /** By the player's clutch: throttle while it is held, when it comes out (s from the start of the lights, or after they went out), and from when it is in again (s after that) */
  clutch?: { revs: number; at?: number; after?: number; again?: number };
}
const bunch = (drivers: number[], from: number, apart: number, speed: number, cars: string[] = []): Racer[] => drivers.map((driver, i) => ({ driver, at: [from - i * apart, i % 2 ? 1.5 : -1.5, speed], ...(cars.length ? { car: cars[i % cars.length] } : {}) }));
const grid = (drivers: number[]): Racer[] => drivers.map((driver) => ({ driver }));
/** Another player in a room's race: at (s) it wants to be so far right of the middle (m) and this fast (m/s) */
interface Guest {
  car: string;
  slot: number;
  /** Metres along the lap at the start */
  from: number;
  wants: [number, number, number][];
  /** From when to when (s) it isn't in the race, not on the road, a hazard, silent */
  away?: [number, number][];
  hazard?: [number, number][];
  /** From when to when (s) it keeps beside which of the computer's cars: so far ahead of it and to its right (m) */
  beside?: [number, number, number, number, number][];
}
/** A room's race with computer drivers, on its host's computer: the host's car is the player's */
interface Rooms {
  name: string;
  car: string;
  where: Where;
  seconds: number;
  rate: number;
  seed: number;
  skill: number;
  damage: "off" | "reduced" | "full";
  collisions: "on" | "ghost_lap1" | "protected" | "off";
  weather?: WeatherPresetId;
  laps: number;
  minutes?: number;
  stops?: number;
  grid: number;
  /** The computer's, and the host's */
  slots: number[];
  slot: number;
  /** When the start is (s), and of a rolling one how fast and until when */
  starts: number;
  rolls?: [number, number];
  player: Player;
  guests: Guest[];
  /** The host's car isn't driven, from when to when (s); and it lets all through */
  paused?: [number, number][];
  lets?: [number, number][];
  /** From when on the race is known to end after so many laps */
  ends?: [number, number];
  shoves?: Race["shoves"];
  /** At (s) the host's car is put behind which of the computer's: so far back, to its right (m) and faster (m/s) */
  rams?: [number, number, number, number, number][];
}
const within = (times: [number, number][] | undefined, now: number) => (times ?? []).some(([from, to]) => now >= from && now < to);
const guest = (car: string, slot: number, from: number, wants: Guest["wants"], more: Partial<Guest> = {}): Guest => ({ car, slot, from, wants, ...more });
const ROOMS: Rooms[] = [
  { name: "rooms: two and two on contact", car: R33, where: "pad", seconds: 130, rate: 60, seed: 11, skill: 85, damage: "reduced", collisions: "on", laps: 3, grid: 4, slots: [0, 2], slot: 1, starts: 2, player: { car: R33, drives: [[0, [0, 30]], [40, [2, 27]], [80, null]] }, guests: [guest(R33, 3, 1950, [[0, 1.5, 30], [30, -2, 33], [70, 0, 25]], { beside: [[20, 22, 0, 0.5, 1.75], [50, 51, 1, -3, -1.7], [90, 90.4, 0, 4.2, 0.4]] })], rams: [[35, 1, 6, 0.3, 6], [60, 0, 5.5, -1, 9]] },
  { name: "rooms: a truce on the first lap", car: R32, where: "padModel", seconds: 150, rate: 100, seed: 12, skill: 95, damage: "full", collisions: "ghost_lap1", laps: 3, grid: 5, slots: [1, 3], slot: 0, starts: 1, player: { car: VW, drives: [[0, [0, 24]], [50, [1.5, 22]], [100, [-1, 26]]] }, guests: [guest(VW, 2, 1960, [[0, 0, 24], [60, 1, 27]]), guest("somebody-elses", 4, 1940, [[0, -1, 28], [50, 2, 24], [90, 0, 30]], { hazard: [[60, 66]], beside: [[30, 31, 0, 1, 1.7], [62, 64, 1, 1, 1.8], [80, 82, 0, 2, -1.75]] })], rams: [[25, 0, 6, 0, 7], [110, 1, 6, 0.2, 7]] },
  { name: "rooms: nobody touches", car: VW, where: "pad", seconds: 90, rate: 60, seed: 13, skill: 70, damage: "off", collisions: "off", laps: 2, grid: 3, slots: [0, 2], slot: 1, starts: 1, player: { car: VW, drives: [[0, [0, 26]]] }, guests: [], rams: [[30, 0, 6, 0, 8]] },
  { name: "rooms: rolling, the host away", car: R33, where: "pad", seconds: 140, rate: 60, seed: 14, skill: 90, damage: "reduced", collisions: "protected", laps: 3, grid: 4, slots: [1, 2], slot: 0, starts: 1, rolls: [22, 6], player: { car: R33, drives: [[0, [0, 22]], [7, [1, 29]]] }, guests: [guest(R33, 3, 1900, [[0, 0, 22], [7, -1, 31]], { away: [[50, 58], [90, 95]], beside: [[70, 72, 0, -1, 1.8], [80, 80.5, 1, 4, 0], [110, 111, 1, 0, 1.75]] })], rams: [[43, 0, 5, 0, 8], [105, 1, 5, 0, 8], [120, 1, 6, 0.4, 5]], paused: [[30, 42], [100, 104]], lets: [[42, 47], [104, 107]] },
  { name: "rooms: lapped, and an early flag", car: R33, where: "padModel", seconds: 200, rate: 60, seed: 15, skill: 100, damage: "reduced", collisions: "on", laps: 6, grid: 4, slots: [0, 3], slot: 2, starts: 1, player: { car: VW, drives: [[0, [0, 13]]] }, guests: [guest(VW, 1, 1990, [[0, 1, 15], [90, -1, 12]])], ends: [130, 3] },
  { name: "rooms: against the clock, with stops", car: R33, where: "pits", seconds: 330, rate: 30, seed: 16, skill: 92, damage: "full", collisions: "ghost_lap1", laps: 7, minutes: 5, stops: 1, grid: 4, slots: [1, 3], slot: 0, starts: 1, player: { car: R33, drives: [[0, null]] }, guests: [guest(R33, 2, 1970, [[0, 0, 28], [150, 1.5, 33]])], ends: [301, 7] },
  { name: "rooms: in changing weather", car: VW, where: "padModelPits", seconds: 300, rate: 30, seed: 17, skill: 80, damage: "reduced", collisions: "on", weather: "dynamic", laps: 9, stops: 1, grid: 4, slots: [0, 1], slot: 3, starts: 1, player: { car: VW, drives: [[0, [0, 25]], [100, null]] }, guests: [guest(R32, 2, 1970, [[0, 2, 26], [120, -1, 23]])] },
  { name: "rooms: wrecks", car: R32, where: "padModel", seconds: 120, rate: 60, seed: 18, skill: 60, damage: "full", collisions: "on", laps: 4, grid: 6, slots: [0, 1, 2, 3], slot: 5, starts: 1, player: { car: R32, breaks: true, drives: [[0, [0, 30]], [60, [2, 30]]] }, guests: [guest(R32, 4, 1950, [[0, 1, 29], [50, 0, 0], [70, 0, 30]], { beside: [[35, 36, 1, 0.5, 1.8], [80, 81, 3, 0, -1.8]] })], rams: [[30, 2, 5.4, 0, 14], [85, 0, 5.4, 1, 10]], shoves: [[25, 0, 0, 0, 40], [45, 2, 2.5, -10, 0], [60, 1, 0, 0, -36]] },
  ...[21, 22, 23, 24, 25, 26].map((seed): Rooms => ({
    name: `rooms: close together ${seed}`, car: [VW, R33, R32][seed % 3], where: seed % 2 ? "pad" : "padModel", seconds: 100, rate: seed % 2 ? 60 : 100, seed, skill: 55 + ((seed * 13) % 45), damage: "full", collisions: (["on", "ghost_lap1", "protected"] as const)[seed % 3], laps: 3, grid: 5, slots: [seed % 5, (seed + 2) % 5], slot: (seed + 1) % 5, starts: 0.5,
    player: { car: [R33, R32, VW][seed % 3], drives: [[0, [0, 27]], [25, [((seed * 3) % 5) - 2, 29]], [55, [((seed * 7) % 5) - 2, 25]]] },
    guests: [guest([R33, R32, VW][(seed + 1) % 3], (seed + 3) % 5, 1940 + (seed % 7), [[0, 1, 28], [20, ((seed * 5) % 5) - 2, 30], [50, 0, 24], [75, -1, 31]]), guest([R33, R32, VW][seed % 3], (seed + 4) % 5, 1925 - (seed % 5), [[0, -1, 26], [30, ((seed * 11) % 5) - 2, 32], [60, 1, 27]], { hazard: [[40, 43]], beside: [[72 + (seed % 3), 73.5 + (seed % 3), seed % 2, (seed % 4) - 1.5, seed % 2 ? 1.75 : -1.75], [88, 88.6, (seed + 1) % 2, 4.1, 0.3]] })],
    rams: [[42, seed % 2, 5.5, 0.4, 6 + (seed % 5)], [80, (seed + 1) % 2, 5.5, -0.6, 5]],
  })),
];

const RACES: Race[] = [
  // The hybrids, their flaps and the class of Formula 1 cars
  { name: "hybrids: of 2026, two laps", car: F26, where: "pad", seconds: 110, rate: 60, skill: 92, seed: 711, racers: grid([0, 1, 2, 3, 4]), player: { car: F26, drives: [[0, null]] }, raced: { laps: 2, fuel: true, place: "middle" } },
  { name: "hybrids: of 2026 on a model, with hits", car: F26, where: "padModel", seconds: 110, rate: 100, skill: 85, seed: 712, damage: "full", racers: grid([5, 1, 7, 3]), player: { car: F26, drives: [[0, [0, 40]], [30, [-2, 50]], [60, null]] }, shoves: [[24, 1, 0, 0, 35], [40, 2, 2.5, -10, 0]], raced: { laps: 3, place: "front" } },
  { name: "hybrids: of 2026 rolling, in light rain", car: F26, where: "pad", seconds: 80, rate: 100, skill: 80, seed: 713, weather: "light_rain", racers: grid([5, 1, 7]), player: { car: F26, drives: [[0, null]] }, raced: { laps: 2, place: "back", start: { rolling: true } } },
  { name: "hybrids: of 2025, four laps", car: F25, where: "pad", seconds: 190, rate: 60, skill: 95, seed: 714, racers: grid([0, 1, 2, 3]), player: { car: F25, drives: [[0, null]] }, raced: { laps: 4, place: "back" } },
  { name: "hybrids: of 2025 as the road dries", car: F25, where: "padModel", seconds: 120, rate: 60, skill: 75, seed: 715, weather: "drying", damage: "full", racers: grid([8, 2, 6]), shoves: [[30, 0, 0, 0, 40]], raced: { laps: 3 } },
  { name: "hybrids: prototypes, with hits", car: LMDH, where: "padModel", seconds: 120, rate: 100, skill: 90, seed: 716, damage: "full", racers: grid([0, 4, 6, 9]), player: { car: LMDH, drives: [[0, [0, 34]], [30, null]] }, shoves: [[24, 1, 0, 0, 35]], raced: { laps: 3, fuel: true, place: "middle" } },
  { name: "hybrids: prototypes, a stop each", car: LMDH, where: "pits", seconds: 210, rate: 60, skill: 88, seed: 717, racers: grid([0, 4, 6]), raced: { laps: 4, stops: 1 } },
  { name: "hybrids: GT3 cars around one of 2026", car: AMG, where: "pad", seconds: 90, rate: 60, skill: 90, seed: 718, racers: [{ driver: 0 }, { driver: 1, car: F25 }, { driver: 2, car: LC }], player: { car: F26, drives: [[0, null]] }, raced: { laps: 2, place: "back" } },
  { name: "hybrids: one of each around a GT3 car", car: LMDH, where: "pad", seconds: 90, rate: 60, skill: 70, seed: 719, racers: [{ driver: 0 }, { driver: 1, car: F25 }, { driver: 2, car: F26 }], player: { car: AMG, drives: [[0, null]] }, raced: { laps: 2, place: "front" } },
  // The GT3 cars, alone and against each other
  { name: "gt3: two laps with fuel and hits", car: AMG, where: "padModel", seconds: 130, rate: 100, skill: 92, seed: 701, damage: "full", racers: [{ driver: 0 }, { driver: 1, car: LC }, { driver: 2 }, { driver: 3, car: LC }], player: { car: LC, drives: [[0, [0, 34]], [30, [-2, 38]], [60, null]] }, shoves: [[24, 1, 0, 0, 35], [40, 2, 2.5, -10, 0]], raced: { laps: 2, fuel: true, place: "middle" } },
  { name: "gt3: a stop each", car: LC, where: "pits", seconds: 240, rate: 60, skill: 88, seed: 702, racers: [{ driver: 0 }, { driver: 4, car: AMG }, { driver: 6 }], raced: { laps: 4, stops: 1 } },
  { name: "gt3: rolling, in heavy rain", car: LC, where: "pad", seconds: 60, skill: 80, seed: 703, weather: "heavy_rain", racers: [{ driver: 5 }, { driver: 1, car: AMG }, { driver: 7 }], player: { car: AMG, drives: [[0, null]] }, raced: { laps: 1, place: "back", start: { rolling: true } } },
  { name: "raced: two laps, nobody's", car: R33, where: "pad", seconds: 150, skill: 90, seed: 101, racers: grid([0, 1, 2, 3, 4]), raced: { laps: 2, order: "pace" } },
  { name: "raced: the player from the middle", car: R33, where: "pad", seconds: 170, rate: 100, skill: 85, seed: 102, racers: grid([0, 1, 2, 3, 4]), player: { car: R33, drives: [[0, [0, 30]], [30, [2, 26]], [60, [-1, 28]]] }, raced: { laps: 2, place: "middle", manners: "clean" } },
  { name: "raced: the player's autopilot from the front", car: R33, where: "padModel", seconds: 190, rate: 100, skill: 95, seed: 103, damage: "off", racers: grid([5, 6, 7, 8]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 2, place: "front", manners: "hard" } },
  { name: "raced: the player from the back, soon lapped", car: R32, where: "pad", seconds: 250, rate: 60, skill: 100, seed: 104, racers: grid([0, 1, 2]), player: { car: VW, drives: [[0, [0, 12]]] }, raced: { laps: 4, place: "back", order: "reversed" } },
  { name: "raced: the player goes out", car: VW, where: "pad", seconds: 130, rate: 60, skill: 60, seed: 105, racers: grid([9, 1, 4]), player: { car: VW, drives: [[0, [1, 25]]] }, raced: { laps: 1, place: "random", out: 25 } },
  { name: "raced: hard, with wrecks", car: R32, where: "padModel", seconds: 240, skill: 80, seed: 106, damage: "full", racers: grid([10, 3, 5, 7, 2, 0]), shoves: [[30, 0, 0, 0, 40], [55, 3, 0, 0, -40], [70, 1, 2.5, 0, 0]], raced: { laps: 2, manners: "hard" } },
  // A flashback: over the line, on the way to a rolling start's green flag and after it, out of the pits, before a wreck and after it
  { name: "back: over the line", car: R33, where: "pad", seconds: 140, rate: 100, skill: 85, seed: 901, racers: grid([0, 1, 2, 3, 4]), player: { car: R33, drives: [[0, [0, 30]], [30, [2, 26]], [70, null]] }, raced: { laps: 3, place: "middle" }, back: [[62, 12], [80, 6.5], [81, 0.5]] },
  { name: "back: before wrecks and after them", car: R32, where: "padModel", seconds: 130, skill: 80, seed: 902, damage: "full", racers: grid([10, 3, 5, 7, 2, 0]), player: { car: VW, breaks: true, drives: [[0, [0, 26]]] }, shoves: [[30, 0, 0, 0, 40], [55, 3, 0, 0, -36], [70, 1, 2.5, 0, 0], [96, 4, 0, 0, 38]], raced: { laps: 2, manners: "hard" }, back: [[36, 8], [66, 9], [92, 40]] },
  { name: "back: out of the pits", car: R33, where: "pits", seconds: 240, skill: 90, seed: 903, racers: grid([0, 1, 2, 3, 4]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 5, stops: 1, worn: [[10, 0, 400], [40, 2, 400]] }, back: [[58, 3], [66, 5], [75, 14], [120, 40], [160, 10]] },
  { name: "back: as the weather changes", car: VW, where: "padModelPits", seconds: 330, rate: 30, skill: 85, seed: 904, weather: "dynamic", weatherSeed: 32, racers: grid([1, 6, 4]), raced: { laps: 9, stops: 1, two: true }, back: [[90, 20], [180, 60], [250, 30]] },
  { name: "back: before a rolling start's green flag", car: R33, where: "pad", seconds: 45, rate: 100, skill: 80, seed: 905, racers: grid([5, 1, 2, 3]), player: { car: VW, drives: [[0, [0, 18]], [16, null]] }, raced: { laps: 1, start: { rolling: true } }, back: [[4, 2], [18, 15], [35, 8]] },
  { name: "back: before the time was up", car: R33, where: "pad", seconds: 400, rate: 30, skill: 95, seed: 906, racers: grid([1, 8]), player: { car: R32, drives: [[0, [0, 30]]] }, raced: { minutes: 5, place: "front" }, back: [[310, 30], [330, 10]] },
  ...[911, 912, 913, 914].map((seed): Race => ({
    name: `back: under flags ${seed}`, car: [VW, R33, R32][seed % 3], where: seed % 2 ? "pad" : "padModel", seconds: 90, rate: 100, skill: 60 + ((seed * 7) % 40), seed, damage: "full", racers: grid([5, 6, 7, 1, 2, 3].slice(0, 5 + (seed % 2))),
    player: { car: [R33, R32, VW][seed % 3], drives: [[0, [0, 30]], [18, [((seed * 3) % 7) - 3, 28]], [40, [((seed * 5) % 7) - 3, 34]], [62, [2, 26]]] },
    shoves: [[24 + (seed % 3), seed % 5, 0, 0, seed % 2 ? 45 : -45], [30, (seed + 2) % 5, 2.8, -10, 0], [33, (seed + 3) % 5, -2.8, -12, 2], [58, (seed + 1) % 5, 3, -15, 0]],
    raced: { laps: 3, place: (["back", "middle", "front"] as const)[seed % 3], manners: "hard" }, back: [[37, 2 + (seed % 3)], [47, 7], [66, 12]],
  })),
  // Through the pits: for the stops a race asks for, for its tyres, its damage and the weather
  { name: "stops: one each, right of the lap", car: R33, where: "pits", seconds: 260, skill: 90, seed: 501, racers: grid([0, 1, 2, 3, 4]), raced: { laps: 5, stops: 1 } },
  { name: "stops: two each on two compounds, left of the lap", car: VW, where: "padModelPits", seconds: 340, skill: 80, seed: 502, damage: "off", racers: grid([5, 6, 7]), player: { car: VW, drives: [[0, [0, 27]], [90, null]] }, raced: { laps: 5, stops: 2, two: true, place: "middle" } },
  { name: "stops: against the clock, rolling", car: R33, where: "pits", seconds: 660, rate: 30, skill: 95, seed: 503, racers: grid([8, 1]), raced: { minutes: 10, stops: 1, two: true, start: { rolling: true } } },
  { name: "stops: worn tyres and a spare lap", car: R32, where: "padModelPits", seconds: 260, skill: 85, seed: 504, racers: grid([2, 9, 4, 0]), raced: { laps: 5, stops: 1, worn: [[20, 0, 400], [70, 2, 400], [100, 3, 150], [130, 1, 400]] } },
  { name: "stops: nobody asks, but for wrecks", car: R33, where: "pits", seconds: 260, skill: 80, seed: 505, damage: "full", racers: grid([10, 3, 5, 7]), shoves: [[25, 0, 0, 0, 40], [30, 1, 0, 0, -40], [62, 3, 1, 12, 25]], raced: { laps: 5, manners: "hard" } },
  ...[506, 507, 508].map((seed): Race => ({ name: `stops: in changing weather ${seed}`, car: [R33, VW, R32][seed % 3], where: seed % 2 ? "pits" : "padModelPits", seconds: 400, rate: 30, skill: 70 + (seed % 3) * 15, seed, weather: "dynamic", weatherSeed: [32, 23, 13][seed % 3], racers: grid([seed % 11, (seed + 3) % 11, (seed + 7) % 11]), raced: { laps: 8, stops: seed % 2, two: true } })),
  { name: "stops: rain from the start, dry later", car: R32, where: "pits", seconds: 420, rate: 30, skill: 85, seed: 509, weather: "drying", racers: grid([1, 6, 4]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 9, stops: 1, two: true } },
  { name: "stops: started anew with cars in the pits", car: R33, where: "pits", seconds: 300, skill: 90, seed: 510, racers: grid([0, 1, 2]), raced: { laps: 3, stops: 1, worn: [[10, 0, 400]], again: 62 } },
  { name: "stops: too many cars for the boxes", car: VW, where: "pits", seconds: 200, rate: 30, skill: 60, seed: 511, racers: grid([0, 1, 2, 3, 4, 5, 6, 7, 8, 9]), player: { car: VW, drives: [[0, [2, 20]]] }, raced: { laps: 3, stops: 1, place: "front" } },
  { name: "stops: more than anybody makes", car: R33, where: "pits", seconds: 340, rate: 30, skill: 88, seed: 512, racers: grid([3, 8]), raced: { laps: 5, stops: 3, two: true } },
  { name: "stops: for repairs", car: R33, where: "padModelPits", seconds: 330, rate: 60, skill: 70, seed: 513, damage: "reduced", racers: grid([2, 5, 9]), shoves: [[30, 0, 0, 0, 24], [30, 1, 0, 0, 30], [75, 2, 0, 0, 27], [118, 1, 0, 0, 20]], raced: { laps: 5, stops: 1 } },
  { name: "stops: nobody asks, but for hits", car: R32, where: "padModelPits", seconds: 330, rate: 60, skill: 70, seed: 514, racers: grid([0, 6, 10]), shoves: Array.from({ length: 9 }, (_, i): [number, number, number, number, number] => [38 + 9 * i, i % 3, 0, 0, 20]), raced: { laps: 5 } },
  { name: "raced: after qualifying", car: R33, where: "pad", seconds: 70, rate: 60, skill: 90, seed: 817, racers: grid([0, 3, 5, 8]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 1, place: "front", qualified: [49400, 48666] } },
  { name: "raced: after qualifying without a lap of one's own", car: VW, where: "pad", seconds: 25, rate: 100, skill: 80, seed: 818, racers: grid([1, 2, 7]), player: { car: VW, drives: [[0, [0, 25]]] }, raced: { laps: 1, order: "reversed", qualified: [null, 63918] } },
  { name: "raced: after qualifying, by the clutch", car: R32, where: "pad", seconds: 25, rate: 200, skill: 95, seed: 819, racers: grid([4, 9]), player: { car: R32, drives: [[0, [0, 40]]] }, raced: { laps: 1, qualified: [53000, 53832], start: { clutch: { revs: 0.45, after: 0.3 } } } },
  { name: "raced: after qualifying, when nobody drove the usual lap", car: R33, where: "pad", seconds: 15, rate: 100, skill: 85, seed: 820, racers: grid([0, 2, 6, 7]), player: { car: R33, drives: [[0, [0, 30]]] }, raced: { laps: 1, order: "reversed", place: "middle", qualified: [48000, null] } },
  { name: "raced: after qualifying, rolling", car: R33, where: "pad", seconds: 25, rate: 100, skill: 85, seed: 821, racers: grid([0, 2, 6]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 1, qualified: [47000, 48666], start: { rolling: true } } },
  { name: "raced: against the clock", car: R33, where: "pad", seconds: 430, rate: 60, skill: 95, seed: 107, racers: grid([1, 8]), player: { car: R32, drives: [[0, [0, 27]], [200, null]] }, raced: { minutes: 5, place: "random" } },
  // Whoever runs into others is judged, and what barriers and others break may put the player out
  ...[301, 302, 303, 304, 305, 306].map((seed): Race => ({
    name: `raced: the player runs into others ${seed}`, car: [VW, R33, R32][seed % 3], where: seed % 2 ? "pad" : "padModel", seconds: 60, rate: 100, skill: (seed * 41) % 100, seed, damage: seed % 3 ? "full" : "reduced", racers: grid([5, 6, 7, 1, 2, 3].slice(0, 3 + (seed % 4))),
    player: { car: [R33, R32, VW][seed % 3], breaks: true, drives: [[0, [0, 40]], [9, [-3, 34]], [16, [3, 38]], [24, [0, 30]], [33, [-1, 45]], [42, seed % 2 ? null : [9, 30]]] },
    shoves: Array.from({ length: 13 }, (_, n): [number, number, number, number, number] => [4 + 3.5 * n, (seed + n) % (4 + (seed % 4)), n % 5 === 4 ? 2 : 0, 10 + ((seed * (n + 3) * 7) % 21), ((n % 3) - 1) * (3 + (seed % 5))]),
    raced: { laps: 1, place: seed % 2 ? "back" : "middle", manners: "hard" },
  })),
  // One is wrecked, others spin: flags, the virtual safety car, and a player who passes, speeds, or gives places back
  ...[401, 402, 403, 404, 405, 406, 407, 408].map((seed): Race => ({
    name: `raced: flags ${seed}`, car: [VW, R33, R32][seed % 3], where: (["pad", "padModel"] as const)[seed % 2], seconds: 100, rate: 100, skill: 60 + ((seed * 7) % 40), seed, damage: "full", racers: grid([5, 6, 7, 1, 2, 3, 9, 8].slice(0, 5 + (seed % 4))),
    player: { car: [R33, R32, VW][seed % 3], breaks: seed % 4 === 0, drives: [[0, [0, 30]], [18, [((seed * 3) % 7) - 3, 24 + (seed % 5) * 3]], [40, [((seed * 5) % 7) - 3, 34 - (seed % 4) * 5]], [48, seed % 3 ? [0, 8] : null], [58, [2, 26]], [75, seed % 2 ? null : [-2, 36]]] },
    shoves: [[24 + (seed % 3), seed % 5, 0, 0, seed % 2 ? 45 : -45], [30, (seed + 2) % 5, 2.8, -10, 0], [33, (seed + 3) % 5, -2.8, -12, 2], [62, (seed + 1) % 5, 3, -15, 0]],
    raced: { laps: 3, place: (["back", "middle", "front"] as const)[seed % 3], manners: "hard" },
  })),
  // The player lifts for the safety car, more than it has to: nobody may take that for a broken car
  ...[431, 433, 435, 437, 439, 441].map((seed): Race => ({
    name: `raced: lifts for the safety car ${seed}`, car: [VW, R33, R32][seed % 3], where: (["pad", "padModel"] as const)[seed % 2], seconds: 60, rate: 100, skill: 70 + ((seed * 7) % 30), seed, damage: "full", racers: grid([5, 6, 7, 1, 2, 3].slice(0, 5 + (seed % 2))),
    player: { car: [R33, R32, VW][seed % 3], drives: [[0, [0, 30]], ...Array.from({ length: 4 }, (_, n): [number, [number, number]][] => [[16 + 10 * n, [(seed % 3) - 1, 11 + ((seed >> 1) % 6)]], [22.5 + 10 * n, [(seed % 3) - 1, 30]]]).flat()] },
    shoves: [[20 + (seed % 3), seed % 4, 0, 0, seed % 2 ? 45 : -45]],
    raced: { laps: 3, place: seed % 2 ? "front" : "middle", manners: "hard" },
  })),
  // Slow, on a road where nobody gets by: the blue flag, a warning and what follows
  ...[411, 412].map((seed): Race => ({ name: `raced: in the leaders' way ${seed}`, car: R33, where: "narrow", seconds: 210, rate: 60, skill: 95, seed, racers: grid([0, 1]), player: { car: VW, drives: [[0, [0, 11]], [seed === 411 ? 150 : 1000, [3, 8]]] }, raced: { laps: 4, place: "back" } })),
  // Never leaves the grid: who starts behind has to find a way round, and the flags are out for it
  ...[421, 422].map((seed): Race => ({ name: `raced: the player stays on the grid ${seed}`, car: seed === 421 ? VW : R32, where: seed === 421 ? "pad" : "padModel", seconds: 65, rate: 100, skill: 85, seed, racers: grid([5, 6, 7, 1, 2, 3, 9, 8]), player: { car: VW, drives: [[0, [0, 0]]] }, raced: { laps: 3, place: seed === 421 ? "middle" : "front" } })),
  // Burning fuel: for its laps, for a time, too little and too much from the garage, more than a tank holds
  { name: "raced: with fuel", car: R33, where: "pad", seconds: 180, skill: 90, seed: 501, racers: [{ driver: 0 }, { driver: 1, car: VW }, { driver: 2, car: R32 }], player: { car: VW, drives: [[0, [0, 24]], [60, null]] }, raced: { laps: 3, fuel: true } },
  { name: "raced: with fuel, over a time", car: VW, where: "padModel", seconds: 60, skill: 80, seed: 502, racers: grid([3, 4]), player: { car: R32, drives: [[0, [0, 24]]] }, raced: { minutes: 10, fuel: true, ownFuel: 5, place: "front" } },
  { name: "raced: with fuel, a second start", car: VW, where: "pad", seconds: 60, skill: 80, seed: 506, race: 2, racers: [{ driver: 3 }, { driver: 4, car: R32 }], raced: { laps: 20, fuel: true } },
  { name: "raced: with fuel, rolling", car: R32, where: "narrow", seconds: 40, skill: 80, seed: 503, racers: grid([3, 4]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 40, fuel: true, ownFuel: -3, place: "middle", start: { rolling: true } } },
  { name: "raced: with fuel, more than fits", car: R32, where: "pad", seconds: 30, skill: 80, seed: 504, racers: grid([3]), player: { car: VW, drives: [[0, [0, 24]]] }, raced: { laps: 500, fuel: true } },
  { name: "raced: with fuel, not enough of it", car: R33, where: "pad", seconds: 560, skill: 80, seed: 505, racers: grid([3]), player: { car: R33, drives: [[0, [0, 60]]] }, raced: { laps: 12, fuel: true, ownFuel: -100 } },
  { name: "raced: a second start", car: VW, where: "pad", seconds: 60, skill: 70, seed: 108, race: 2, racers: grid([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10]), raced: { laps: 1 } },
  { name: "raced: rolling, nobody's", car: R33, where: "pad", seconds: 75, skill: 90, seed: 201, racers: grid([0, 1, 2, 3, 4]), raced: { laps: 1, start: { rolling: true } } },
  { name: "raced: rolling, the player last, limited", car: R33, where: "pad", seconds: 40, rate: 100, skill: 70, seed: 202, racers: grid([5, 1, 2, 3, 4]), player: { car: VW, drives: [[0, [0, 40]], [20, [-2, 30]]] }, raced: { laps: 1, start: { rolling: true, limited: true } } },
  { name: "raced: rolling, the player first and too fast", car: R32, where: "pad", seconds: 100, rate: 100, skill: 60, seed: 203, racers: grid([5, 1, 2]), player: { car: VW, drives: [[0, [0, 25]]] }, raced: { laps: 1, place: "front", start: { rolling: true } } },
  { name: "raced: rolling, a little too fast through the middle", car: R32, where: "pad", seconds: 30, rate: 100, skill: 60, seed: 204, racers: grid([5, 1, 2, 9]), player: { car: R33, drives: [[0, [3, 18.2]]] }, raced: { laps: 1, place: "middle", start: { rolling: true } } },
  { name: "raced: rolling, the player's autopilot", car: R33, where: "padModel", seconds: 60, rate: 100, skill: 95, seed: 205, racers: grid([5, 6, 7, 8, 0, 1]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 1, place: "middle", start: { rolling: true } } },
  { name: "raced: rolling, the player's autopilot for a while", car: VW, where: "pad", seconds: 30, rate: 100, skill: 50, seed: 206, racers: grid([5, 6, 7]), player: { car: VW, drives: [[0, [-4, 14]], [3, null], [8, [2, 17]], [14, null]] }, raced: { laps: 1, start: { rolling: true } } },
  { name: "raced: rolling, the first hardly moves", car: R33, where: "pad", seconds: 40, rate: 100, skill: 85, seed: 207, racers: grid([5, 6, 7, 1]), player: { car: R33, drives: [[0, [0, 2]], [15, [0, 20]]] }, raced: { laps: 1, place: "front", start: { rolling: true } } },
  { name: "raced: rolling, the first dawdles", car: R33, where: "pad", seconds: 40, rate: 100, skill: 85, seed: 208, racers: grid([5, 6, 7, 1]), player: { car: R33, drives: [[0, [2, 6.5]], [25, [0, 20]]] }, raced: { laps: 1, place: "front", start: { rolling: true } } },
  { name: "raced: rolling, the first is out", car: R33, where: "pad", seconds: 25, rate: 100, skill: 85, seed: 209, racers: grid([5, 6, 7, 1]), player: { car: R33, drives: [[0, [0, 16]]] }, raced: { laps: 1, place: "front", out: 4, start: { rolling: true } } },
  { name: "raced: rolling, the player is put elsewhere", car: R33, where: "pad", seconds: 25, rate: 100, skill: 85, seed: 210, racers: grid([5, 6, 7, 1]), player: { car: R33, drives: [[0, [0, 16]]] }, raced: { laps: 1, place: "back", start: { rolling: true, moved: [4, 500] } } },
  { name: "raced: rolling, in heavy rain", car: R32, where: "pad", seconds: 40, skill: 75, seed: 211, weather: "heavy_rain", racers: grid([5, 6, 7, 1]), player: { car: R32, drives: [[0, null]] }, raced: { laps: 1, place: "back", start: { rolling: true } } },
  { name: "raced: rolling, knocked about", car: R33, where: "pad", seconds: 40, skill: 75, seed: 212, damage: "full", racers: grid([5, 6, 7, 1, 2, 3]), shoves: [[2, 1, 1.5, 0, 2], [3, 0, 0, -6, 0], [5, 4, 0, 0, 40]], raced: { laps: 1, start: { rolling: true } } },
  ...[221, 222, 223, 224].map((seed): Race => ({ name: `raced: rolling, ${seed}`, car: [VW, R33, R32][seed % 3], where: seed % 2 ? "narrow" : "padModel", seconds: 24, skill: (seed * 37) % 100, seed, racers: grid([10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0].slice(0, 5 + (seed % 7))), raced: { laps: 1, order: (["qualifying", "pace", "reversed"] as const)[seed % 3], start: { rolling: true } } })),
  // The player across the road and at another speed than theirs, dry and wet
  ...[231, 232, 233, 234, 235, 236].map((seed): Race => ({
    name: `raced: rolling, a wandering player ${seed}`, car: [VW, R33, R32][seed % 3], where: seed % 2 ? "narrow" : "pad", seconds: 18, rate: 100, skill: (seed * 53) % 100, seed, ...(seed % 3 ? { weather: "heavy_rain" as const } : {}),
    racers: grid([10, 9, 8, 7, 6, 5, 4, 3].slice(0, 4 + (seed % 5))), player: { car: R33, drives: [[0, [((seed * 7) % 9) - 4, 12 + (seed % 7)]], [3, [((seed * 5) % 9) - 4, 19]], [6, [((seed * 3) % 9) - 4, 8]], [9, [((seed * 11) % 9) - 4, 21]]] },
    raced: { laps: 1, place: (["front", "middle", "back"] as const)[(seed >> 1) % 3], start: { rolling: true } },
  })),
  { name: "raced: by the clutch", car: R33, where: "pad", seconds: 20, rate: 200, skill: 85, seed: 231, racers: grid([5, 6, 7, 1]), player: { car: R33, drives: [[0, [0, 40]]] }, raced: { laps: 1, place: "middle", start: { clutch: { revs: 0.5, after: 0.24 } } } },
  { name: "raced: by the clutch, far too soon", car: R32, where: "pad", seconds: 60, rate: 200, skill: 85, seed: 232, racers: grid([5, 6]), player: { car: VW, drives: [[0, [0, 40]]] }, raced: { laps: 1, start: { clutch: { revs: 0.6, at: 3.4 } } } },
  { name: "raced: by the clutch, a little too soon", car: R32, where: "pad", seconds: 12, rate: 200, skill: 85, seed: 233, racers: grid([5, 6]), player: { car: VW, drives: [[0, [0, 40]]] }, raced: { laps: 1, start: { clutch: { revs: 0.45, at: 4.2, again: 0.75 } } } },
  { name: "raced: by the clutch, one who sleeps", car: R32, where: "pad", seconds: 14, rate: 200, skill: 85, seed: 234, racers: grid([5, 6]), player: { car: R33, drives: [[0, [0, 40]]] }, raced: { laps: 1, start: { clutch: { revs: 0, after: 3.2 } } } },
  { name: "raced: by the clutch, the autopilot's", car: R32, where: "pad", seconds: 15, rate: 200, skill: 85, seed: 235, racers: grid([5, 6]), player: { car: R33, drives: [[0, null]] }, raced: { laps: 1, start: { clutch: { revs: 0.5, after: 0.2 } } } },
  ...[111, 112, 113, 114, 115, 116, 117, 118].map((seed): Race => ({ name: `raced: off the grid, ${seed}`, car: [VW, R33, R32][seed % 3], where: "pad", seconds: 10, skill: 50, seed, racers: grid([0, 1, 2, 3, 4, 5, 6].slice(0, 3 + (seed % 5))), player: { car: R33, drives: [[0, seed % 2 ? null : [0, 20]]] }, raced: { laps: 1, place: (["random", "random", "middle", "back"] as const)[seed % 4], order: (["qualifying", "pace", "reversed"] as const)[seed % 3] } })),

  ...[61, 62, 63].map((seed): Race => ({ name: `eight off the grid, ${seed}`, car: [VW, R33, R32][seed % 3], where: "pad", seconds: 130, skill: [100, 80, 60][seed % 3], seed, racers: [4, 2, 7, 0, 5, 1, 3, 6].map((driver) => ({ driver })) })),
  ...[64, 65, 66].map((seed): Race => ({ name: `a bunch, the fast ones behind, ${seed}`, car: [VW, R33, R32][seed % 3], where: seed === 65 ? "padModel" : "pad", seconds: 200, skill: [95, 100, 72][seed % 3], seed, racers: bunch([9, 8, 6, 5, 3, 1, 0], 330, 14, 30) })),
  { name: "rookies in a bunch", car: R33, where: "pad", seconds: 240, skill: 20, seed: 71, damage: "full", racers: bunch([10, 9, 7, 8, 5, 1], 300, 13, 25) },
  { name: "amateurs in a bunch", car: VW, where: "padModel", seconds: 240, skill: 45, seed: 72, racers: bunch([8, 5, 9, 10, 1], 300, 13, 25) },
  { name: "slow cars among fast ones", car: R33, where: "pad", seconds: 300, skill: 92, seed: 73, racers: bunch([9, 0, 8, 1, 2], 300, 16, 25, [VW, R33, VW, R33, R32]) },
  { name: "lapped on a model", car: R33, where: "padModel", seconds: 260, skill: 85, seed: 74, racers: [{ driver: 9, at: [850, 0, 20], car: VW }, { driver: 0, at: [60, 0, 30] }, { driver: 2, at: [30, 1, 30] }] },
  { name: "a narrow road", car: R33, where: "narrow", seconds: 200, skill: 95, seed: 75, racers: bunch([9, 8, 1, 0, 3], 300, 14, 25, [VW, R33, R32]) },
  { name: "a bunch in heavy rain", car: R33, where: "pad", seconds: 150, skill: 85, seed: 76, weather: "heavy_rain", racers: bunch([8, 6, 1, 0, 4], 300, 14, 25) },
  { name: "a bunch in light rain, on a model", car: R32, where: "padModel", seconds: 150, skill: 70, seed: 77, weather: "light_rain", racers: bunch([8, 6, 1, 0, 4], 300, 14, 25) },
  { name: "cars left standing in a bunch's way", car: R32, where: "padModel", seconds: 170, skill: 85, seed: 78, damage: "full", racers: bunch([4, 3, 1, 0, 2, 7], 330, 15, 25), shoves: [[14, 0, 0, 0, 40], [30, 1, 3, 0, 0], [31, 2, 3, 0, 6], [70, 3, -4, -10, 0], [70.2, 4, 2, -20, -3], [100, 5, 0, 0, 35]] },
  { name: "spun in a crowd", car: VW, where: "pad", seconds: 160, skill: 75, seed: 79, damage: "reduced", racers: bunch([4, 3, 1, 0, 2, 7], 330, 9, 25), shoves: Array.from({ length: 18 }, (_, i): [number, number, number, number, number] => [16 + i * 7.5, i % 6, i % 2 ? 2.5 : -1.8, -6, (i % 5) - 2]) },
  { name: "side by side", car: R33, where: "pad", seconds: 60, skill: 97, seed: 80, racers: [[0, 200, -3], [1, 200, 0], [2, 200, 3], [3, 192, -1.6], [4, 193, 1.7]].map(([driver, s, lateral]) => ({ driver, at: [s, lateral, 30] })) },
  { name: "wheel to wheel, by the step", car: R33, where: "pad", seconds: 20, rate: 500, skill: 95, seed: 81, racers: bunch([3, 1, 0, 2], 300, 8, 30) },
  { name: "the player in a bunch", car: R33, where: "pad", seconds: 150, skill: 88, seed: 82, rate: 100, player: { car: VW, at: [250, 1, 25], drives: [[0, [1, 25]], [40, [-3, 20]], [80, [3, 27]], [110, [0, 22]]] }, racers: bunch([4, 1, 0, 3, 2], 320, 14, 25) },
  { name: "the player stops on the road", car: R32, where: "pad", seconds: 130, skill: 80, seed: 83, rate: 100, player: { car: R33, at: [330, 0, 25], drives: [[0, [0, 22]], [16, [2, 0]], [60, [-2, 18]], [90, [-4, 0]]] }, racers: bunch([4, 1, 0, 3, 2], 300, 14, 25) },
  { name: "the player's autopilot in a bunch", car: R33, where: "pad", seconds: 170, skill: 90, seed: 84, rate: 100, player: { car: R33, at: [280, 1, 25], drives: [[0, null], [70, [0, 20]], [90, null]] }, racers: bunch([9, 8, 0, 1, 2], 330, 14, 25) },
  { name: "the player's autopilot, slower than all, in the way of leaders", car: R33, where: "padModel", seconds: 220, skill: 98, seed: 85, rate: 100, player: { car: VW, at: [700, 0, 20], drives: [[0, null]] }, racers: bunch([0, 1, 2, 3], 250, 16, 30) },

  { name: "five laps of the best", car: R33, where: "pad", seconds: 230, skill: 100, seed: 4, racers: [{ driver: 0 }] },
  { name: "a rookie's laps, with mistakes", car: VW, where: "pad", seconds: 270, skill: 0, seed: 11, racers: [{ driver: 10 }] },
  { name: "an amateur on a model", car: R32, where: "padModel", seconds: 200, skill: 35, seed: 5, racers: [{ driver: 1 }] },
  { name: "a field spread round the lap", car: R33, where: "padModel", seconds: 100, skill: 95, seed: 21, racers: [0, 1, 2, 3, 4, 5].map((driver) => ({ driver, at: [60 + driver * 290, 0, 25] })) },
  { name: "knocked about and into walls", car: R32, where: "padModel", seconds: 150, skill: 80, seed: 9, damage: "full", racers: [{ driver: 2, at: [40, 1, 30] }, { driver: 6, at: [900, 0, 20] }], shoves: [[6, 0, 0.35, 0, 0], [12, 0, 1.6, 0, 3], [12, 1, -0.3, 0, -1], [40, 1, 2.5, 0, 0], [62, 0, 0, 0, 16], [63, 1, 0, 0, 7], [95, 0, 3, 0, -18], [110, 1, 0.5, 5, 22]] },
  { name: "a second race, with less damage", car: VW, where: "padModel", seconds: 90, skill: 90, seed: 9, race: 2, damage: "reduced", racers: [{ driver: 7, at: [60, 0, 35] }], shoves: [[4, 0, 0, 0, 20], [30, 0, 0, 0, -20], [55, 0, 2.2, 0, 0]] },
  { name: "without damage", car: VW, where: "padModel", seconds: 40, skill: 90, seed: 3, damage: "off", racers: [{ driver: 8, at: [60, 0, 35] }], shoves: [[4, 0, 0, 0, 20]] },
  { name: "in rain from the start", car: R33, where: "pad", seconds: 110, skill: 95, seed: 2, weather: "light_rain", racers: [{ driver: 3 }] },
  { name: "in heavy rain", car: VW, where: "padModel", seconds: 90, skill: 60, seed: 8, weather: "heavy_rain", racers: [{ driver: 5 }] },
  { name: "as the road dries, cars all round it", car: R32, where: "pad", seconds: 170, skill: 85, seed: 6, weather: "drying", racers: [0, 4, 9].map((driver, i) => ({ driver, at: [100 + i * 600, 0, 20] })) },
  { name: "into changing weather", car: R33, where: "pad", seconds: 240, skill: 75, seed: 13, weather: "dynamic", racers: [{ driver: 1 }] },
  { name: "rain that comes and goes", car: R33, where: "pad", seconds: 390, skill: 75, seed: 13, weather: "dynamic", weatherSeed: 32, racers: [{ driver: 1 }] },
  { name: "off slicks for the rain", car: VW, where: "pad", seconds: 215, skill: 80, seed: 13, weather: "dynamic", weatherSeed: 23, racers: [{ driver: 4 }] },
  { name: "until slicks again", car: R32, where: "pad", seconds: 610, rate: 30, skill: 85, seed: 6, weather: "drying", racers: [{ driver: 1 }] },
  { name: "a wreck, taken away", car: R32, where: "padModel", seconds: 60, skill: 85, seed: 6, damage: "full", racers: [{ driver: 1, at: [60, 0, 35] }, { driver: 3, at: [900, 0, 20] }], shoves: [[4, 0, 0, 0, 40]] },
  { name: "waiting for another to pass", car: R33, where: "pad", seconds: 40, skill: 85, seed: 6, racers: [{ driver: 1, at: [260, 0, 25] }, { driver: 3, at: [130, 0, 20] }], shoves: [[1, 0, 2, -3, 14]] },
  { name: "at the simulation's own rate", car: R32, where: "pad", seconds: 25, rate: 500, skill: 95, seed: 1, racers: [{ driver: 0 }] },
  ...[41, 42, 43].map((seed): Race => ({ name: `rookies all round, ${seed}`, car: [VW, R33, R32][seed % 3], where: "padModel", seconds: 90, skill: 0, seed, racers: [10, 9, 8, 7, 6, 5].map((driver, i) => ({ driver, at: [60 + i * 290, 0, 25] })) })),
  { name: "in each other's air", car: R33, where: "pad", seconds: 60, skill: 95, seed: 17, racers: [0, 1, 2, 3].map((driver, i) => ({ driver, at: [200 - i * 28, 0, 30] })) },
  { name: "knocks of every size", car: R32, where: "pad", seconds: 200, skill: 60, seed: 19, racers: [{ driver: 3, at: [60, 0, 25] }], shoves: Array.from({ length: 24 }, (_, i): [number, number, number, number, number] => [6 + i * 8, 0, (i % 2 ? -1 : 1) * (0.3 + ((i * 7) % 24) * 0.12), ((i * 5) % 7) - 3, (((i * 11) % 13) - 6) * 1.3]) },
  { name: "a long time in heavy rain", car: R32, where: "pad", seconds: 200, skill: 90, seed: 4, weather: "heavy_rain", racers: [{ driver: 2 }] },
  ...[31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60].map((seed): Race => ({ name: `starts, ${seed}`, car: [VW, R33, R32][seed % 3], where: "pad", seconds: 7, skill: 5 + ((seed - 31) * 18) % 95, seed, racers: [{ driver: seed % 11 }] })),
];

function race(r: Race) {
  const track = circuit(r.where);
  const L = track.totalLengthM;
  const first = new F12026CarSim(track, null, CARS[r.player?.car ?? r.car], { aiLite: !r.player });
  const drivers = r.racers.map((x) => [...AI_DRIVERS, ...AI_RESERVE_DRIVERS][x.driver]);
  const sims = r.racers.map((x) => new F12026CarSim(track, null, CARS[x.car ?? r.car], { aiLite: true }).createAiPeerCar());
  if (r.player) sims.push(first);
  // As the game does with each car
  for (const sim of [first, ...sims]) if (sim.vehicleId === F26) sim.setOvertakingRules("straight-mode-2026");
  for (const sim of sims) {
    putOn(sim, r.where);
    if (!grounds[r.where]) continue;
    // Made on this ground from the start: the wheels keep the angle that settling turned them to, and a flat spot reads it
    for (const wheel of sim.vehicle.wheels) wheel.rotationRad = 0;
    sim.resetToStartGrid();
  }
  const field = new AiOpponentField(track, first, drivers, undefined, { spectate: !r.player, peers: sims.slice(0, drivers.length), classId: r.name.startsWith("hybrids") ? undefined : "gt3", seed: r.seed, skill: r.skill, damage: r.damage ?? "reduced", gridOrder: "pace" });
  // As the game does with the player's car
  if (r.player && first.overtakingRules)
    first.raceControl = {
      get racing() {
        return field.raceRulesActive;
      },
      get aidsLocked() {
        return field.aidsLockedFor(first);
      },
      earnedAtDetection: () => field.detectionEarnedFor(first),
    };
  const env = (field as unknown as { environment: import("../../src/lib/sim/track-environment").TrackEnvironment }).environment;
  env.setConditions({ weather: r.weather ?? "clear", timeOfDay: "midday", timeScale: 1, seed: r.weatherSeed ?? 3 });
  env.setSimRealism({ tyreWearScale: 1, thermalGripScale: 1, wetSeverity: 1, fuelUse: false, coldGarageStart: true });
  for (const [i, sim] of sims.entries()) {
    const at = sim === first ? r.player?.at : r.racers[i].at;
    if (at) sim.resetToStartGrid = () => sim.teleportToDistance(at[0], at[2], at[1]);
  }
  type Car = { craft: unknown; control: AiCarControl; clock: { distM: number; lapsDone: number; bestLapMs: number | null }; stats: Record<string, number>; damage: { overall: number }; retired: boolean; removed: boolean; biasM: number };
  const inside = field as unknown as Record<string, (...a: never[]) => unknown> & { cars: Car[]; phase: string; raceLaps: number; raceTimeS: number };
  // Without a race nobody is judged, and there are no flags
  const control = inside.raceControl as unknown as RaceIncidents;
  if (!r.raced) control.cautionOf = () => 0;
  if (!r.raced) for (const name of ["updateVsc", "updateYellows", "judgeYellowPasses", "judgeBlueFlags"]) inside[name] = () => undefined;
  inside.raceLaps = r.raced?.laps ?? 999;
  let waits = 0;
  const clearBehind = inside.clearBehind.bind(field) as (car: unknown) => boolean;
  inside.clearBehind = ((car: Car) => {
    const clear = clearBehind(car);
    if (!clear && car.control.mode === "stopped") waits++;
    return clear;
  }) as never;
  const standing = !r.racers[0].at && !r.raced?.start?.rolling;
  const slots = sims.map((_, i) => i);
  if (!r.raced) inside.assignGrid = (() => inside.cars.forEach((c, i) => ((c as unknown as { gridSlot: number }).gridSlot = slots[i]))) as never;
  if (r.raced) {
    field.raceMinutes = r.raced.minutes;
    field.gridOrder = r.raced.order ?? "qualifying";
    field.playerGrid = r.raced.place ?? "back";
    field.aggressionAdd = RACE_AGGRESSION_OFFSET[r.raced.manners ?? "normal"];
    field.fuelUse = r.raced.fuel ?? false;
    field.pitStopsRequired = r.raced.stops ?? 0;
    if (r.raced.qualified) field.qualifying = { playerMs: r.raced.qualified[0], refLapMs: r.raced.qualified[1], refBase: 1 };
    field.twoDryCompounds = r.raced.two ?? false;
    if (r.raced.ownFuel) first.applyChassisSetup({ ...first.chassisSetup, fuelDeltaKg: r.raced.ownFuel });
    for (const sim of sims) onOwnGround(sim, r.where);
  }
  if (r.raced?.start?.clutch) {
    first.autoGearbox = false;
    first.autoClutch = false;
    first.restInNeutral = true;
  }
  for (let n = 0; n < (r.race ?? 1); n++) field.startRace(standing);
  if (!r.raced) field.phase = "racing";
  // The crew of the player's car keeps its damage
  const hits: number[] = [];
  if (r.player) {
    const mine = inside.cars.at(-1)! as unknown as { damage: { registerImpact(hit: { localX: number; localZ: number; speedMs: number; source: string }): unknown } };
    const breaks = mine.damage.registerImpact.bind(mine.damage);
    mine.damage.registerImpact = (hit) => {
      if (hit.source === "car") hits.push(hit.localX, hit.localZ, hit.speedMs);
      return r.player!.breaks ? breaks(hit) : null;
    };
    first.setDamageEffects = () => undefined;
    first.assistPreset = "pro";
    first.autoGearbox = first.autoClutch = !r.raced?.start?.clutch;
    first.aiSelfRecovery = false;
    first.aiPaceScale = 0.93;
    first.aiSkill = 80;
  }
  const drives = [...(r.player?.drives ?? [])];
  let byHand: [number, number] | null = null;
  // (each `status()` counts for its gaps' changes)
  const forms = () => (inside.rollingFormationStatus as unknown as () => { paceMs: number } | undefined).call(field);
  let lastLateral = 0;
  let pedals = [0, 0];
  const how = r.raced?.start;
  // Behind the line (past half the lap) the web forms up for a rolling start
  if ((inside as unknown as { rollingFormation: boolean }).rollingFormation !== (how?.rolling ?? false)) throw new Error(`${r.name}: starts behind the line`);
  const dt = 1 / (r.rate ?? 60);
  const hash = new Hash();
  const coolDown = new CoolDown();
  const jumps = new JumpStartWatch();
  const tooFast = new RollingStartSpeedWatch();
  const reaction = new ReactionWatch();
  let penalty = 0;
  let moved = how?.moved;
  let lightsOutAt: number | null = null;
  const cars = inside.cars as unknown as { label: string }[];
  /** All that a race says of itself */
  const say = () => {
    const now = field.status();
    const phases = ["lights", "racing", "finished"];
    const carOf = (code: string | undefined) => cars.findIndex((c) => c.label === code);
    const number = (y: unknown) => (typeof y === "number" ? y : y ? 1 : -1);
    const split = (x: { driverCode: string; gapS: number; changeS?: number } | undefined) => (x ? [carOf(x.driverCode), x.gapS, number(x.changeS)] : [-1]);
    const why = (x: string | undefined) => [undefined, "damage", "collision", "wall_impact", "suspension", "track_limits", "time_limit"].indexOf(x);
    const all = [phases.indexOf(now.phase), now.lightsOn, r.player ? now.position : 0, now.lap, number(now.totalLaps), number(now.timeLeftS), ...split(now.splits?.ahead), ...split(now.splits?.behind)];
    if (r.where in LANES) all.push((inside as unknown as { finalLaps: number | null }).finalLaps ?? inside.raceLaps);
    for (const x of now.standings) if (r.where in LANES) all.push(x.pitStops ?? 0, x.pitBox?.elapsedS ?? -1, x.pitBox?.totalS ?? -1);
    for (const x of now.standings) all.push(carOf(x.driverCode), x.lap, x.gapToLeaderS, number(x.intervalS), number(x.finished), number(x.retired), number(x.bestLapMs), number(x.lastLapMs), number(x.trackS), number(x.inPit));
    for (const x of now.results ?? []) all.push(carOf(x.driverCode), number(x.finishTimeS), number(x.gapS), x.lapsDown, x.lapsCompleted, number(x.bestLapMs), number(x.dnf), why(x.dnfReason), number(x.gridPosition));
    if (now.results) all.push(number(now.resultsFinal));
    if (r.raced?.qualified) for (const x of now.qualifying ?? []) all.push(carOf(x.code), number(x.lapMs));
    if (r.raced?.qualified) all.push(now.countdownS ?? -1);
    for (const car of inside.cars as unknown as { code: string }[]) all.push(control.penaltyOf(car.code), control.cautionOf(car.code, inside.raceTimeS));
    const calls = control.live(inside.raceTimeS).slice(0, 2);
    if (calls.length !== (now.raceControl?.length ?? 0)) throw new Error("a call that isn't shown");
    for (const call of calls) {
      const words = `${call.text} ${call.detail ?? ""}`;
      const flag = [/double yellow/i, /VSC ending/, /VSC|Virtual|Green flag/, /yellow/i].findIndex((x) => x.test(words));
      all.push(["investigation", "penalty", "warning", "nfa", "retired", "yellow", "green"].indexOf(call.kind), call.atS, [0, 2, 4, 3, 1][flag + 1]);
    }
    all.push(now.doubleYellow ? 2 : now.yellow ? 1 : 0, carOf(now.blueFlag), number(now.blueFlagWarn), now.vsc ? (now.vsc.phase === "ending" ? 1 : 0) : -1);
    if (now.vsc) all.push(now.vsc.deltaS, now.vsc.graceS, now.vsc.speedKmh);
    all.push(carOf(now.giveBack?.code));
    if (now.giveBack) all.push(number(now.giveBack.double), now.giveBack.remainingS, now.giveBack.progress);
    if (how) {
      const forms = now.rollingFormation;
      const stage = forms ? (forms.stage === "formation" ? 0 : forms.stage === "ready" ? 1 : 5 - forms.countdown!) : -1;
      all.push(stage, forms?.paceMs ?? -1, forms?.distanceToLineM ?? -1, penalty, number(jumps.jumped), number(jumps.big || tooFast.big), (jumps.jumped ? null : reaction.ms) ?? -1);
    }
    for (const y of all) hash.add(y);
    return now;
  };
  const hashes: string[] = [];
  const shoves = [...(r.shoves ?? [])];
  const modes = ["racing", "startled", "spinning", "stopped", "rejoining", "retired"];
  const tyres = ["soft", "medium", "hard", "intermediate", "wet"];
  const seen: Record<string, number> = {};
  let changes = "";
  const worn = [...(r.raced?.worn ?? [])];
  let again = r.raced?.again ?? Infinity;
  // Where everybody was after each frame, for a flashback
  type Was = Parameters<typeof field.restoreField>[0][number] & { lapCount?: number; outLap?: boolean };
  const back = [...(r.back ?? [])];
  const frames: Was[][] = [];
  const remember = () => {
    const was: Was[] = [];
    for (const [i, sim] of sims.entries()) {
      const car = inside.cars[i] as unknown as { id: string; removed: boolean; pitRun: unknown; clock: { distM: number } };
      if (car.removed) continue;
      const { x, y, z } = sim.worldPosition;
      const q = sim.worldQuaternion;
      const mine = sim === first;
      const pit = mine ? sim.telemetry.pitLane : car.pitRun !== null;
      const pose = poseFromReplayCar({ id: "", x, y, z, qx: q.x, qy: q.y, qz: q.z, qw: q.w, speedKmh: sim.telemetry.speedKmh, s: sim.sMeters, pit, ...(mine ? { lap: sim.telemetry.lapCount, outLap: sim.telemetry.outLap } : {}) } as never);
      was.push({ id: mine ? "player" : car.id, y, qx: 0, qy: 0, qz: 0, qw: 1, distM: car.clock.distM, ...pose } as Was);
    }
    frames.push(was);
  };
  for (let k = 0; k * dt < r.seconds; k++) {
    if (again <= k * dt) {
      again = Infinity;
      field.startRace(standing);
    }
    while (back.length && back[0][0] <= k * dt) {
      const by = Math.round(back.shift()![1] / dt);
      const was = frames[frames.length - 1 - by];
      const me = was.find((c) => c.id === "player");
      if (me) {
        first.restorePose(me);
        lastLateral = first.lateralOffsetM;
      }
      field.restoreField(was, by * dt);
      frames.length -= by;
    }
    while (worn.length && worn[0][0] <= k * dt) {
      const [, i, by] = worn.shift()!;
      for (const wheel of sims[i].vehicle.wheels) wheel.bandWear[1] += by;
    }
    while (shoves.length && shoves[0][0] <= k * dt) {
      const [, i, turn, along, across] = shoves.shift()!;
      // Nothing touches one that the marshals took away
      if (inside.cars[i].removed) continue;
      const at = track.getSampleAtDistance(sims[i].sMeters);
      sims[i].applyRigidBodyCollision(0, 0, at.tangent.x * along + at.binormal.x * across, at.tangent.z * along + at.binormal.z * across, turn);
    }
    if (r.raced?.out !== undefined && k * dt >= r.raced.out && !(inside.cars.at(-1) as Car).retired) (inside.cars.at(-1) as unknown as { damage: { terminal: boolean; dirty: boolean } }).damage.terminal = (inside.cars.at(-1) as unknown as { damage: { dirty: boolean } }).damage.dirty = true;
    if (r.player) {
      while (drives.length && drives[0][0] <= k * dt) byHand = drives.shift()![1];
      first.aiAutopilot = byHand === null;
      const across = k ? (first.lateralOffsetM - lastLateral) / dt : 0;
      lastLateral = first.lateralOffsetM;
      const [lane, speed] = byHand ?? [0, 0];
      const bend = track.sampleCurvatureAtDistance!((first.sMeters + 0.3 * Math.max(0, first.vxMs)) % L);
      const to = (y: number, most: number) => Math.max(-most, Math.min(most, y));
      const mine = inside.cars.at(-1) as Car;
      if (r.raced) coolDown.update(first, { finished: inside.phase === "finished", retired: mine.retired, roadHalfWidthM: track.getSampleAtDistance(first.sMeters).width / 2 }, dt);
      if (r.raced) first.aiPaceScale = 0.93 * coolDown.paceScale;
      if (r.raced) first.inRace = field.raceRulesActive;
      if (moved && moved[0] <= k * dt) {
        first.teleportToDistance(moved[1], 16, 0);
        moved = undefined;
      }
      const frozen = field.playerFrozen;
      if (!frozen) lightsOutAt ??= k * dt;
      const inputs = { ...EMPTY, analogSteer: to(0.012 * (lane - first.lateralOffsetM) - 0.02 * across + 6 * bend, 0.5), throttle: Math.max(0, to(0.3 * (speed - first.vxMs), 1)), brake: Math.max(0, to(0.15 * (first.vxMs - speed), 1)) } as ControlInputs;
      if (how?.clutch) {
        const { revs, at, after, again } = how.clutch;
        const from = at ?? (lightsOutAt === null ? Infinity : lightsOutAt + after!);
        const out = k * dt - from;
        inputs.clutch = again !== undefined && out > again ? 1 : 1 - Math.max(0, Math.min(1, out / 0.3));
        (inputs as unknown as { clutchBound: boolean }).clutchBound = true;
        if (out < 0) inputs.throttle = revs;
      }
      if (how?.limited) {
        const pace = byHand ? forms()?.paceMs : undefined;
        first.speedLimiterMs = pace;
        if (pace !== undefined) Object.assign(inputs, (({ throttle, brake }) => ({ throttle, brake }))(applySpeedLimiter(Math.abs(first.vxMs), pace, inputs.throttle, inputs.brake)));
      }
      first.gridHold = frozen && how?.clutch !== undefined && !field.gridStanding;
      if (!frozen || first.gridHold) first.step(dt, coolDown.active ? (coolDown.inputs() as ControlInputs) : inputs);
      pedals = [inputs.throttle, inputs.clutch ?? 0];
    }
    hits.length = 0;
    field.update(dt);
    if (r.back) remember();
    if (how && r.player) {
      const lit = inside.phase === "lights";
      const add = (seconds: number) => {
        penalty += seconds;
        field.penalisePlayer(seconds, "jump_start", "");
      };
      if (jumps.update(dt, lit && how.clutch !== undefined, first.vxMs, lit ? field.status().position : undefined, first.sMeters, L) === "verdict") add(jumps.penaltyS);
      if (!first.aiAutopilot && tooFast.update(dt, forms() !== undefined, Math.abs(first.vxMs) * 3.6, forms()?.paceMs ?? 0, true) === "penalty") add(tooFast.lastAddedS);
      if (!how.rolling) reaction.update(dt, lit, how.clutch !== undefined, pedals[0], pedals[1]);
    }
    for (const [i, sim] of sims.entries()) {
      const car = inside.cars[i];
      if (car.removed) continue;
      lookAt(sim, hash);
      if (r.raced?.fuel) hash.add(sim.fuelKg);
      if (sim === first) {
        for (const y of [car.biasM, car.clock.distM, car.clock.lapsDone, ...hits]) hash.add(y);
        if (sim.aiAutopilot) hash.add(Math.min(999, sim.aiSpeedCapMs));
        continue;
      }
      for (const y of [modes.indexOf(car.control.mode), car.biasM, sim.aiPaceScale, Math.min(999, sim.aiSpeedCapMs), car.clock.distM, car.clock.lapsDone, car.damage.overall, tyres.indexOf(sim.tireCompound)]) hash.add(y);
      if (r.where in LANES) {
        const { pitRun, pitWant, pitStops, pitLaps } = car as unknown as { pitRun: { phase: string; laneM: number } | null; pitWant: { compound: string } | null; pitStops: number; pitLaps: number[] };
        for (const y of [pitRun ? ["in", "service", "out"].indexOf(pitRun.phase) : -1, pitRun?.laneM ?? 0, pitWant ? tyres.indexOf(pitWant.compound) : -1, pitStops, pitLaps.length]) hash.add(y);
        if (pitRun) seen.pits = (seen.pits ?? 0) + dt;
      }
      seen[car.control.mode] = (seen[car.control.mode] ?? 0) + dt;
      if (!changes.endsWith(`${i}${sim.tireCompound} `)) changes += sims.length > 1 && changes.includes(`${i}${sim.tireCompound}`) ? "" : `${(k * dt).toFixed(0)}s:${i}${sim.tireCompound} `;
    }
    if (r.raced && k % 15 === 0) say();
    if ((k + 1) % CHUNK === 0) hashes.push(hash.text);
  }
  if (r.raced?.fuel) console.error(`  fuel left: ${sims.map((x) => x.fuelKg.toFixed(2)).join(", ")}`);
  const ends = inside.cars.slice(0, drivers.length).map((c) => ({ laps: c.clock.lapsDone, best: c.clock.bestLapMs, spins: c.stats.spins, mistakes: c.stats.mistakes, recoveries: c.stats.stuckRecoveries, marshals: c.stats.marshalRecoveries, contacts: c.stats.contacts, retired: c.retired, removed: c.removed }));
  console.error(`${r.name}: ${Object.entries(seen).map(([m, s]) => `${m} ${s.toFixed(1)}`).join(", ")}, waits ${waits}; ${changes}\n  ${ends.map((e) => JSON.stringify(e)).join("\n  ")}`);
  if (r.raced) console.error(`  ${control.messages.map((m) => `${m.atS.toFixed(1)} ${m.text}, ${m.detail ?? ""}`).join("; ")}`);
  if (r.raced) console.error(`  ${say().results?.map((x) => `${x.driverCode} ${x.lapsCompleted} ${x.finishTimeS?.toFixed(1)}${x.dnf ? ` ${x.dnfReason}` : ""}`).join(", ")}`);
  return { ...r, ends, hashes };
}

// In a room the web's drivers are told of the stops that the race asks for, but never plan them: mended here
const startRoomRace = AiOpponentField.prototype.startRoomRace;
AiOpponentField.prototype.startRoomRace = function (opts) {
  startRoomRace.call(this, opts);
  const field = this as unknown as { pitLane: unknown; raceLaps: number; pitStopsRequired: number; cars: { ai: unknown; pitLaps: number[]; rng: () => number }[] };
  if (field.pitLane) for (const car of field.cars) if (car.ai) car.pitLaps = plannedStopLaps(field.raceLaps, field.pitStopsRequired, car.rng);
};

/** As `room` in tests/computer_drivers_test.cpp */
function room(r: Rooms) {
  const track = circuit(r.where);
  const L = track.totalLengthM;
  const make = (car: string, light: boolean) => {
    const sim = new F12026CarSim(track, null, CARS[car], { aiLite: light });
    return light ? sim.createAiPeerCar() : sim;
  };
  const settle = (sim: F12026CarSim) => {
    putOn(sim, r.where);
    if (!grounds[r.where]) return;
    for (const wheel of sim.vehicle.wheels) wheel.rotationRad = 0;
    sim.resetToStartGrid();
  };
  const host = make(r.player.car, false);
  settle(host);
  const ai: F12026CarSim[] = [];
  host.createAiPeerCar = () => {
    const sim = make(r.car, true);
    settle(sim);
    ai.push(sim);
    return sim;
  };
  const env = new TrackEnvironment(track, { ...DEFAULT_SESSION_CONDITIONS, weather: r.weather ?? "clear", timeOfDay: "midday", timeScale: 1, seed: 3 });
  env.setSimRealism({ tyreWearScale: 1, thermalGripScale: 1, wetSeverity: 1, fuelUse: false, coldGarageStart: true });
  const rolling = r.rolls !== undefined;
  host.resetToStartGrid(rolling, r.slot, rolling ? r.grid : undefined, true);
  const id = (i: number) => `bot_${i + 1}`;
  const people = r.guests.map((_, i) => `peer_${i}`);
  const names = Array.from({ length: r.grid }, () => "?");
  names[r.slot] = "host";
  r.slots.forEach((slot, i) => (names[slot] = id(i)));
  r.guests.forEach((g, i) => (names[g.slot] = people[i]));
  const start = { id: "race", grid: names, laps: r.laps, ...(r.minutes ? { raceMinutes: r.minutes } : {}), startType: rolling ? "rolling" : "standing", collisions: r.collisions, rules: { damage: r.damage, pitStops: r.stops ?? 0 } };
  const roster = r.slots.map((_, i) => ({ id: id(i), code: `B${i}`, name: `B${i}`, color: "#fff" }));
  const drivers = new RoomAiDrivers({ track, hostCar: host, environment: env, start, roster, localPeerId: "host", skill: r.skill, trackId: "test_pad", inPitlane: () => false, seed: r.seed } as never);
  const inside = drivers.field as unknown as { cars: { id: string; sim: { sMeters: number }; control: AiCarControl; clock: { distM: number; lapsDone: number; finishTimeS: number | null; finishLaps: number | null; bestLapMs: number | null }; damage: { overall: number }; stats: Record<string, number>; pitStops: number; pitRun: { phase: string } | null; removed: boolean; retired: boolean; biasM: number; isPlayer: boolean; ai: unknown }[]; classId: string };
  if (inside.classId !== "gt3") throw new Error("another class of drivers");
  const mine = inside.cars.find((c) => c.isPlayer)!;
  host.assistPreset = "pro";
  host.autoGearbox = host.autoClutch = true;
  host.aiSelfRecovery = false;
  host.aiPaceScale = 0.93;
  host.aiSkill = 80;
  host.setDamageEffects = () => undefined;
  const lapped = new LappedGhosts();
  const past = (dist: number) => !inOpeningLapGhost(dist, L);
  const hits: number[] = [];
  const told: Record<string, unknown>[] = [];
  // The other players, as they are drawn
  const all = r.guests.map((g, i) => {
    const s = g.from;
    return { ...g, peerId: people[i], s, driven: s - L, lateral: g.wants[0][1], speed: rolling ? r.rolls![0] : 0, fin: null as number | null };
  });
  const distOf = (name: string) => (name === "host" ? mine.clock.distM : name.startsWith("bot") ? inside.cars.filter((c) => c.ai)[Number(name.slice(4)) - 1].clock.distM : all[people.indexOf(name)].driven);
  const finOf = (name: string) => (name === "host" ? mine.clock.finishTimeS : name.startsWith("bot") ? inside.cars.filter((c) => c.ai)[Number(name.slice(4)) - 1].clock.finishTimeS : all[people.indexOf(name)].fin);
  const between = (a: string, b: string) => {
    if (r.collisions === "off" || finOf(a) !== null || finOf(b) !== null) return false;
    if (lapped.ghosted(a, distOf(a), b, distOf(b), L)) return false;
    return r.collisions === "on" || (past(distOf(a)) && past(distOf(b)));
  };
  let pace: number | undefined;
  let ends: number | null = null;
  const race = {
    get rollingTargetPaceMs() { return pace; },
    lapsToRun: () => 0,
    get flagOut() { return mine.clock.finishTimeS !== null || all.some((g) => g.fin !== null); },
    get endLaps() { return ends; },
    finalLaps: null,
    lapClock: mine.clock,
    ghostsOpeningLap: ghostsOpeningLap(r.collisions),
    openingLapDone: past,
    clearHold: ghostsOpeningLap(r.collisions) ? new ClearHold() : null,
    damage: { registerImpact: (hit: { localX: number; localZ: number; speedMs: number }) => hits.push(hit.localX, hit.localZ, hit.speedMs) },
    stewardHost: false,
    collisionsActiveWith: (_: unknown, peer: string) => between("host", peer),
    collisionsActiveBetween: (_: unknown, a: string, b: string) => between(a, b),
    takeFinish: (peer: string, finish: { timeS: number; laps: number; bestLapMs: number | null }) => told.push({ peer, time: finish.timeS, laps: finish.laps, best: finish.bestLapMs }),
    retireCar: (peer: string) => told.push({ peer, out: true }),
  };
  const drives = [...r.player.drives];
  let byHand: [number, number] | null = null;
  let lastLateral = 0;
  const dt = 1 / r.rate;
  const hash = new Hash();
  const hashes: string[] = [];
  const shoves = [...(r.shoves ?? [])];
  const rams = [...(r.rams ?? [])];
  const modes = ["racing", "startled", "spinning", "stopped", "rejoining", "retired"];
  const seen: Record<string, number> = {};
  const to = (y: number, most: number) => Math.max(-most, Math.min(most, y));
  const wakes: Parameters<typeof peerWakeEmitters>[2] = [];
  for (let k = 0; k * dt < r.seconds; k++) {
    const now = k * dt;
    const racing = now >= r.starts;
    const raceTime = racing ? now - r.starts : 0;
    const paused = within(r.paused, now);
    pace = rolling && racing && now < r.rolls![1] ? r.rolls![0] : undefined;
    ends = r.ends && now >= r.ends[0] ? r.ends[1] : null;
    while (shoves.length && shoves[0][0] <= now) {
      const [, i, turn, along, across] = shoves.shift()!;
      const at = track.getSampleAtDistance(ai[i].sMeters);
      ai[i].applyRigidBodyCollision(0, 0, at.tangent.x * along + at.binormal.x * across, at.tangent.z * along + at.binormal.z * across, turn);
    }
    while (rams.length && rams[0][0] <= now) {
      const [, i, back, right, faster] = rams.shift()!;
      host.teleportToDistance((ai[i].sMeters - back + L) % L, ai[i].vxMs + faster, ai[i].lateralOffsetM + right);
      lastLateral = host.lateralOffsetM;
    }
    while (drives.length && drives[0][0] <= now) byHand = drives.shift()![1];
    host.aiAutopilot = byHand === null;
    const across = k ? (host.lateralOffsetM - lastLateral) / dt : 0;
    lastLateral = host.lateralOffsetM;
    const [lane, speed] = byHand ?? [0, 0];
    const bend = track.sampleCurvatureAtDistance!((host.sMeters + 0.3 * Math.max(0, host.vxMs)) % L);
    host.inRace = racing && mine.clock.finishTimeS === null;
    if (racing && !paused)
      host.step(dt, { ...EMPTY, analogSteer: to(0.012 * (lane - host.lateralOffsetM) - 0.02 * across + 6 * bend, 0.5), throttle: Math.max(0, to(0.3 * (speed - host.vxMs), 1)), brake: Math.max(0, to(0.15 * (host.vxMs - speed), 1)) } as ControlInputs);
    const players = all.flatMap((g) => {
      const wants = g.wants.filter(([at]) => at <= now).at(-1)!;
      const before = g.lateral;
      if (racing) {
        g.speed += to(wants[2] - g.speed, 8 * dt);
        g.lateral += to(wants[1] - g.lateral, 1.5 * dt);
        g.s = (g.s + g.speed * dt) % L;
        g.driven += g.speed * dt;
        const beside = g.beside?.find(([from, until]) => now >= from && now < until);
        if (beside) {
          const [, , i, ahead, right] = beside;
          g.driven += ((((ai[i].sMeters + ahead - g.s) % L) + 1.5 * L) % L) - 0.5 * L;
          g.s = (ai[i].sMeters + ahead + L) % L;
          g.lateral = ai[i].lateralOffsetM + right;
          g.speed = ai[i].vxMs;
        }
        if (g.fin === null && g.driven >= r.laps * L) g.fin = raceTime;
      }
      if (within(g.away, now)) return [];
      const at = track.getSampleAtDistance(g.s);
      const aside = (g.lateral - before) / dt;
      const velocity = new Vector3(at.tangent.x * g.speed + at.binormal.x * aside, 0, at.tangent.z * g.speed + at.binormal.z * aside);
      const yaw = g.speed > 1 ? Math.atan2(velocity.x, velocity.z) : Math.atan2(at.tangent.x, at.tangent.z);
      return [{
        peerId: g.peerId, driverCode: g.peerId, teamColorHex: "", vehicle: g.car, trackS: g.s,
        position: new Vector3(at.position.x + at.binormal.x * g.lateral, at.position.y, at.position.z + at.binormal.z * g.lateral),
        quaternion: new Quaternion(0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2)), linearVelocity: velocity, yawRateRadS: 0, speedKmh: g.speed * 3.6, throttle: 0.5, brake: 0,
        contactReady: true, stale: false, desync: false, hazard: within(g.hazard, now), ghost: false, race: { id: "race", dist: g.driven, fin: g.fin },
      }];
    });
    peerWakeEmitters(track, players as never, wakes);
    // In the web a car taken off the road still stirs the air where it was: mended here
    const off = inside.cars.filter((c) => c.ai && c.removed).map((c) => c.sim as unknown);
    if (racing) env.update(dt, [...ai.filter((sim) => !off.includes(sim)), ...(paused ? [] : [host])], wakes);
    hits.length = 0;
    // The web looks for a car near where it was last; the port near where it says it is, which these leaps need
    for (const g of all) for (const c of inside.cars) if (c.id === `remote:${g.peerId}`) c.sim.sMeters = g.s;
    drivers.update({ dtS: dt, hostMs: now * 1000, frame: { phase: racing ? "racing" : "lights", raceTimeS: raceTime }, race, players, hostPaused: paused, hostSafetyGhost: paused || within(r.lets, now) } as unknown as RoomAiFrame);
    if (racing) {
      const cars = inside.cars.filter((c) => c.ai);
      for (const [i, sim] of ai.entries()) {
        const car = cars[i];
        if (car.removed) continue;
        lookAt(sim, hash);
        for (const y of [modes.indexOf(car.control.mode), car.biasM, Math.min(999, sim.aiSpeedCapMs), car.clock.distM, car.clock.lapsDone, car.damage.overall, car.pitRun ? ["in", "service", "out"].indexOf(car.pitRun.phase) : -1, car.pitStops]) hash.add(y);
        seen[car.control.mode] = (seen[car.control.mode] ?? 0) + dt;
      }
      lookAt(host, hash);
      for (const y of [mine.clock.distM, mine.clock.lapsDone, ...hits]) hash.add(y);
      for (const p of drivers.packets()) hash.add((p as { hz?: boolean }).hz ? 1 : 0);
      if (hits.length) seen.hostHits = (seen.hostHits ?? 0) + 1;
    }
    if ((k + 1) % CHUNK === 0) hashes.push(hash.text);
  }
  const ends_ = inside.cars.filter((c) => c.ai).map((c) => ({ laps: c.clock.lapsDone, best: c.clock.bestLapMs, stops: c.pitStops, spins: c.stats.spins, contacts: c.stats.contacts, retired: c.retired, removed: c.removed }));
  const touches = [...drivers.playerContacts.values()].reduce((a, b) => a + b, 0);
  console.error(`${r.name}: ${Object.entries(seen).map(([m, s]) => `${m} ${s.toFixed(1)}`).join(", ")}, touches ${touches}\n  ${ends_.map((e) => JSON.stringify(e)).join("\n  ")}\n  ${JSON.stringify(told)}`);
  return { ...r, ends: undefined, endsAt: r.ends, hashes, touches, told, after: ends_ };
}

void (async () => {
  const bytes = readFileSync("native/tests/pad_model.glb");
  // Each ground from its own copy: making one shifts the model's surfaces a little for the next
  const load = async () => {
    const root = (await new GLTFLoader().parseAsync(bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer, "")).scene;
    root.name = "CircuitTrack";
    root.updateMatrixWorld(true);
    return root;
  };
  // (the walls are of the last, without a pit lane)
  for (const where of ["padModelPits", "padModel", "tallKerbs"] as const) {
    circuit(where);
    grounds[where] = TrackColliderQuery.fromTrackRoot(await load(), getActiveSurfaceTable(), { conformSurfaces: true })!;
  }
  padWalls = TrackWallQuery.fromTrackRoot(await load(), PAD_BARRIERS, roadFacing, pitLaneWallExcluder(getActiveTrackData(1200).pitLane));
  const only = new RegExp(process.env.ONLY ?? "");
  const races = RACES.filter((d) => only.test(d.name));
  const rooms = ROOMS.filter((d) => only.test(d.name));
  type Raced = [number, ReturnType<typeof race> | ReturnType<typeof room>][];
  if (process.env.PART) {
    // The longest first, so that each part gets some of them
    const cost = (d: Race) => (d.racers.length + (d.player ? 1 : 0)) * d.seconds * Math.max(1, (d.rate ?? 60) / 200);
    const order = races.map((d, i) => [cost(d), i]).sort((a, b) => b[0] - a[0] || a[1] - b[1]);
    const mine = <T,>(of: T[]) => of.filter((_, k) => k % PARTS === Number(process.env.PART));
    process.stdout.write(JSON.stringify([...mine(order).map(([, i]): Raced[number] => [i, race(races[i])]), ...mine(rooms.map((r, i) => ({ r, i }))).map(({ r, i }): Raced[number] => [-1 - i, room(r)])]));
    return;
  }
  const shared = await Promise.all(Array.from({ length: PARTS }, (_, k) => new Promise<Raced>((done, failed) => {
    const child = spawn(process.execPath, [...process.execArgv, ...process.argv.slice(1)], { env: { ...process.env, PART: String(k) }, stdio: ["ignore", "pipe", "inherit"] });
    const text: Buffer[] = [];
    child.stdout.on("data", (some: Buffer) => text.push(some));
    child.on("close", (code) => (code === 0 ? done(JSON.parse(Buffer.concat(text).toString())) : failed(new Error(`part ${k} ended with ${code}`))));
  })));
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/computer-drivers-reference.ts", chunk: CHUNK, barriers: PAD_BARRIERS, swings: SWINGS, makings: makings(), fuel: fuelLaps(), stops: stopsAsked(), narrows: NARROWS, races: shared.flat().filter(([i]) => i >= 0).sort((a, b) => a[0] - b[0]).map(([, r]) => r), rooms: shared.flat().filter(([i]) => i < 0).sort((a, b) => b[0] - a[0]).map(([, r]) => r), dialled: DIALLED.filter((d) => only.test(d.name)).map(dialled) })}\n`);
})();
