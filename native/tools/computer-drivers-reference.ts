/**
 * The web version's computer drivers, for tests/computer_drivers_test.cpp:
 * - its cars on their own autopilot with what a race field sets on it (skill, a table of target speeds, a speed cap, room
 *   for others, a firmer hand, waiting for the start) and the lighter physics of a field's cars, on the Test Pad and on
 *   its made-up model;
 * - what makes a driver: skill, dice, the corners of a lap, target speeds, hands and learning, on made-up numbers;
 * - its field (`AiOpponentField`) in races where every driver plans as if alone on the road.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/computer-drivers-reference.ts > native/tests/computer_drivers_reference.json
 */
import { readFileSync } from "node:fs";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { type CarSimProfile, F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { pitLaneWallExcluder, TrackColliderQuery, TrackWallQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { AiCarControl, aiControlTraits } from "../../src/lib/sim/ai-car-control";
import { AI_DRIVERS, AI_RESERVE_DRIVERS } from "../../src/lib/sim/ai-drivers";
import { AiSectionLearner } from "../../src/lib/sim/ai-learning";
import { AiOpponentField } from "../../src/lib/sim/ai-opponents";
import { aiSkillModifiers, buildTargetSpeedProfile, cornerSections, decelEnvelope, gaussian, hashString, inSection, seededRng } from "../../src/lib/sim/ai-tuning";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { roadFacing } from "../../src/lib/sim/track-colliders";
import { DEFAULT_TRACK_EVOLUTION_SAMPLE } from "../../src/lib/sim/track-evolution";
import type { WeatherPresetId } from "../../src/lib/sim/weather";
import { getActiveSurfaceTable, getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import type { ControlInputs } from "../../src/types/f1";

const CHUNK = 250;
const DT = 0.002;
const CARS: Record<string, CarSimProfile> = { "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE, "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE, "nissan-r32-jtcc": NISSAN_R32_SIM_PROFILE };
const [VW, R33, R32] = Object.keys(CARS);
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
}

// --- The Test Pad's made-up model (pad-model.ts). Its lines swing out onto its kerbs: from, to (m), how far to the right (m)

const SWINGS = [[380, 480, -9], [790, 860, -7], [900, 1300, -6.5], [1420, 1620, 7.5]];

/** `tallKerbs`: the model's, where the circuit says how tall its kerbs may stand, so that cars keep off the tallest */
type Where = "pad" | "padModel" | "tallKerbs";
const RAW = readFileSync("test-content/tracks/test_pad/track_data.json", "utf8");
const grounds: Partial<Record<Where, TrackColliderQuery>> = {};
let padWalls: TrackWallQuery;
const PAD_BARRIERS = ["Pad_Armco"];
function circuit(where: Where) {
  const raw = JSON.parse(RAW);
  if (where !== "pad")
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

const makings = () => ({
  drivers: [...AI_DRIVERS, ...AI_RESERVE_DRIVERS].map((d) => [d.code, parseInt(d.teamColorHex.slice(1), 16), d.pace, d.aggression ?? 0, d.consistencyBias ?? 0]),
  skills: [-5, 0, 12.5, 35, 50, 69, 70, 85, 95, 100, 130].map((skill) => {
    const m = aiSkillModifiers(skill);
    return [skill, m.paceMult, m.brakeMarginAdd, m.apexMult, m.lapPaceSigma, m.cornerBrakeSigma, m.mistakesPerLap, m.spread];
  }),
  dice: [0, 1, 77, 0xffffffff, hashString("KIG"), hashString("a longer name")].map((seed) => {
    const rng = seededRng(seed);
    return [seed, rng(), rng(), gaussian(rng), gaussian(rng), rng()];
  }),
  laps: LAPS.map(laps),
  hands: ([[1, 0], [2, 50], [3, 95], [4, 100]] as const).map(([seed, skill]) => hands(seed, skill)),
  learning: [5, 6].map(learning),
});

// --- Races of the web's field, in which each driver plans as if it were alone

interface Racer {
  /** By its place among the drivers */
  driver: number;
  /** Metres along the lap, right of the middle, m/s; none: from the grid */
  at?: [number, number, number];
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
  /** At (s), which racer, turned (rad/s), and pushed along the road and across it to the right (m/s) */
  shoves?: [number, number, number, number, number][];
}
const RACES: Race[] = [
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
  const first = new F12026CarSim(track, null, CARS[r.car], { aiLite: true });
  const drivers = r.racers.map((x) => [...AI_DRIVERS, ...AI_RESERVE_DRIVERS][x.driver]);
  const sims = r.racers.map(() => first.createAiPeerCar());
  for (const sim of sims) {
    putOn(sim, r.where);
    if (!grounds[r.where]) continue;
    // Made on this ground from the start: the wheels keep the angle that settling turned them to, and a flat spot reads it
    for (const wheel of sim.vehicle.wheels) wheel.rotationRad = 0;
    sim.resetToStartGrid();
  }
  const field = new AiOpponentField(track, first, drivers, undefined, { spectate: true, peers: sims, seed: r.seed, skill: r.skill, damage: r.damage ?? "reduced", gridOrder: "pace" });
  const env = (field as unknown as { environment: import("../../src/lib/sim/track-environment").TrackEnvironment }).environment;
  env.setConditions({ weather: r.weather ?? "clear", timeOfDay: "midday", timeScale: 1, seed: r.weatherSeed ?? 3 });
  env.setSimRealism({ tyreWearScale: 1, thermalGripScale: 1, wetSeverity: 1, fuelUse: false, coldGarageStart: true });
  for (const [i, sim] of sims.entries()) {
    // The rubber on the road comes with step 8.15
    const feel = sim.setTrackEvolutionSample.bind(sim);
    sim.setTrackEvolutionSample = () => feel({ ...DEFAULT_TRACK_EVOLUTION_SAMPLE, trackTempC: env.weather.trackTempC });
    const at = r.racers[i].at;
    if (at) sim.resetToStartGrid = () => sim.teleportToDistance(at[0], at[2], at[1]);
  }
  type Car = { craft: unknown; control: AiCarControl; clock: { distM: number; lapsDone: number; bestLapMs: number | null }; stats: Record<string, number>; damage: { overall: number }; retired: boolean; removed: boolean; biasM: number };
  const inside = field as unknown as Record<string, (...a: never[]) => unknown> & { cars: Car[]; phase: string; raceLaps: number; raceTimeS: number };
  // Flags and the safety car are later steps
  for (const name of ["updateVsc", "updateYellows", "judgeYellowPasses", "judgeBlueFlags"]) inside[name] = () => undefined;
  // Each plans alone
  const plan = inside.planTraffic.bind(field) as (dt: number) => void;
  inside.planTraffic = ((dt: number) => {
    const all = inside.cars;
    for (const car of all) {
      inside.cars = [car];
      plan(dt);
    }
    inside.cars = all;
  }) as never;
  inside.raceLaps = 999;
  let waits = 0;
  const clearBehind = inside.clearBehind.bind(field) as (car: unknown) => boolean;
  inside.clearBehind = ((car: Car) => {
    const clear = clearBehind(car);
    if (!clear && car.control.mode === "stopped") waits++;
    return clear;
  }) as never;
  const standing = !r.racers[0].at;
  const slots = r.racers.map((_, i) => i);
  inside.assignGrid = (() => inside.cars.forEach((c, i) => ((c as unknown as { gridSlot: number }).gridSlot = slots[i]))) as never;
  for (let n = 0; n < (r.race ?? 1); n++) field.startRace(standing);
  field.phase = "racing";
  // Behind the line (past half the lap) the web forms up for a rolling start, a later step
  if ((inside as unknown as { rollingFormation: boolean }).rollingFormation) throw new Error(`${r.name}: starts behind the line`);
  const dt = 1 / (r.rate ?? 60);
  const hash = new Hash();
  const hashes: string[] = [];
  const shoves = [...(r.shoves ?? [])];
  const modes = ["racing", "startled", "spinning", "stopped", "rejoining", "retired"];
  const tyres = ["soft", "medium", "hard", "intermediate", "wet"];
  const seen: Record<string, number> = {};
  let changes = "";
  for (let k = 0; k * dt < r.seconds; k++) {
    while (shoves.length && shoves[0][0] <= k * dt) {
      const [, i, turn, along, across] = shoves.shift()!;
      const at = track.getSampleAtDistance(sims[i].sMeters);
      sims[i].applyRigidBodyCollision(0, 0, at.tangent.x * along + at.binormal.x * across, at.tangent.z * along + at.binormal.z * across, turn);
    }
    field.update(dt);
    for (const [i, sim] of sims.entries()) {
      const car = inside.cars[i];
      if (car.removed) continue;
      lookAt(sim, hash);
      for (const y of [modes.indexOf(car.control.mode), car.biasM, sim.aiPaceScale, Math.min(999, sim.aiSpeedCapMs), car.clock.distM, car.clock.lapsDone, car.damage.overall, tyres.indexOf(sim.tireCompound)]) hash.add(y);
      seen[car.control.mode] = (seen[car.control.mode] ?? 0) + dt;
      if (!changes.endsWith(`${i}${sim.tireCompound} `)) changes += sims.length > 1 && changes.includes(`${i}${sim.tireCompound}`) ? "" : `${(k * dt).toFixed(0)}s:${i}${sim.tireCompound} `;
    }
    if ((k + 1) % CHUNK === 0) hashes.push(hash.text);
  }
  const ends = inside.cars.map((c) => ({ laps: c.clock.lapsDone, best: c.clock.bestLapMs, spins: c.stats.spins, mistakes: c.stats.mistakes, recoveries: c.stats.stuckRecoveries, marshals: c.stats.marshalRecoveries, contacts: c.stats.contacts, retired: c.retired, removed: c.removed }));
  console.error(`${r.name}: ${Object.entries(seen).map(([m, s]) => `${m} ${s.toFixed(1)}`).join(", ")}, waits ${waits}; ${changes}\n  ${ends.map((e) => JSON.stringify(e)).join("\n  ")}`);
  if (ends.some((e) => e.contacts > 0)) throw new Error(`${r.name}: cars touched`);
  return { ...r, ends, hashes };
}

void (async () => {
  const bytes = readFileSync("native/tests/pad_model.glb");
  const root = (await new GLTFLoader().parseAsync(bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer, "")).scene;
  root.name = "CircuitTrack";
  root.updateMatrixWorld(true);
  for (const where of ["padModel", "tallKerbs"] as const) {
    circuit(where);
    grounds[where] = TrackColliderQuery.fromTrackRoot(root, getActiveSurfaceTable(), { conformSurfaces: true })!;
  }
  padWalls = TrackWallQuery.fromTrackRoot(root, PAD_BARRIERS, roadFacing, pitLaneWallExcluder(getActiveTrackData(1200).pitLane));
  const only = new RegExp(process.env.ONLY ?? "");
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/computer-drivers-reference.ts", chunk: CHUNK, barriers: PAD_BARRIERS, swings: SWINGS, makings: makings(), races: RACES.filter((d) => only.test(d.name)).map(race), dialled: DIALLED.filter((d) => only.test(d.name)).map(dialled) })}\n`);
})();
