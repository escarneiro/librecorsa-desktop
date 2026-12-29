/**
 * What the web version records of made-up laps (`LapRecorder`), what it says of laps that can't have been driven
 * (`lapPlausibilityProblem`), and which best laps it shows for a circuit (ghost-summaries.ts), as fingerprints for
 * `tests/lap_recording_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/lap-recording-reference.ts > native/tests/lap_recording_reference.inc
 */
import { effectiveLapAssists } from "../../src/lib/sim/effective-assists";
import { bestLapForCircuit, bestLapsByVehicleForCircuit, type BestLapSummary } from "../../src/lib/sim/ghost-summaries";
import { lapPlausibilityProblem, sustainedAccelG } from "../../src/lib/sim/lap-plausibility";
import { LapRecorder, validateLapRecording } from "../../src/lib/sim/lap-recorder";
import { lapBoardClass, lapModCar, lapPhysicsVersion, type LapConditions, type LapRecording } from "../../src/lib/sim/lap-types";
import type { VehicleModelId } from "../../src/types/f1";
import { around, printFingerprints, within } from "./fingerprint";

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const of = <T,>(list: readonly T[]): T => list[pick(list.length)];
const textOf = (s: string): number[] => {
  const bytes = Buffer.from(s, "utf8");
  return [bytes.length, ...bytes];
};

const CARS = ["vw-scirocco-gtx", "nissan-r33-jgtc", "lc26", "lc-lmdh"] as const;
const MOD_CARS = [null, null, "mod:test.pack/car_1", "mod:Not One"] as const;
const ASSISTS = ["pro", "semi_pro", "assisted"] as const;
const REALISM = ["casual", "standard", "full"] as const;
const COMPOUNDS = ["soft", "hard", "intermediate", "wet"] as const;
const INPUTS = [null, "keyboard", "controller", "wheel"] as const;

let recorder: LapRecorder;
let clock = 0;
let lapCount = 1;
let runId = 0;
let length = 0;
let hits: number | undefined;
let last: number | null = null;
let at = 0;

function recordings(i: number): number[] {
  if (i % 10 === 0) {
    length = within(1500, 7000);
    recorder = new LapRecorder({
      trackLengthM: length,
      turns: [],
      trackId: chance(0.2) ? "mod:test.pack/ring" : "made_up",
      vehicle: of(CARS),
      modCar: of(MOD_CARS),
      driverName: "Driver",
      driverCode: "DRV",
      ...(chance(0.7) ? { trackGeometry: "0123abcd" } : {}),
    });
    lapCount = 1;
    clock = 0;
    last = null;
    hits = 0;
  }
  if (chance(0.1)) recorder.setContext({ personalBestMs: chance(0.5) ? within(20000, 60000) : null });
  const lapTime = within(19000, 60000);
  const autopilot = chance(0.05);
  let now: Omit<LapConditions, "physicsVersion"> = { assists: "pro", compound: "soft", surface: "dry", realism: "full" };
  let input: (typeof INPUTS)[number] = of(INPUTS);
  // Now and then something changes within the lap
  const changes = chance(0.5);
  const change = () => {
    now = { assists: of(ASSISTS), compound: of(COMPOUNDS), surface: chance(0.2) ? "wet" : "dry", realism: of(REALISM) };
    if (chance(0.5)) now.fixedSetup = true;
    const damage = pick(3);
    if (damage > 0) now.damage = damage === 1;
    input = of(INPUTS);
  };
  if (changes) change();
  const out: number[] = [];
  const step = (sectors: [number, number, number]) => {
    at += 1000;
    if (changes && chance(0.02)) change();
    if (chance(0.003)) hits = chance(0.3) ? undefined : chance(0.3) ? 0 : (hits ?? 0) + 1;
    const trackDistanceM = around(0, length);
    const speedKmh = around(-5, 300);
    const throttle = around(0, 1);
    const brake = around(0, 1);
    const steering = around(-1, 1);
    const gear = pick(8);
    const position = { x: around(-2000, 2000), y: around(-50, 50), z: around(-2000, 2000) };
    const quaternion = { x: around(-1, 1), y: around(-1, 1), z: around(-1, 1), w: around(-1, 1) };
    const wallHardHits = hits;
    Date.now = () => at;
    const done = recorder.update({
      telemetry: { lapCount, currentLapTimeMs: clock, lastLapTimeMs: last, trackDistanceM, speedKmh, throttle, brake, steering, gear, offTrack: false, sectorTimesMs: sectors, lapInvalid: false, lastLapValid: true, runId } as never,
      position,
      quaternion,
      conditions: { ...now, physicsVersion: lapPhysicsVersion((recorder as unknown as { vehicle: VehicleModelId }).vehicle, "made_up"), autopilot },
      input: input ?? undefined,
      wallHardHits,
    } as never);
    if (done) {
      const lap = done.recording as LapRecording;
      out.push(done.summary.deltaToBestMs ?? -1e9, Number(done.summary.isPersonalBest), ...lap.data, ...textOf(lapModCar(lap) ?? ""));
      out.push(...textOf(lap.conditions ? lapBoardClass(lap.conditions) : ""));
      // The order in which a file has it
      out.push(...textOf(JSON.stringify(validateLapRecording(JSON.parse(JSON.stringify(lap))))));
    }
  };
  while (clock < lapTime) {
    step([0, 0, 0]);
    clock += within(20, 900);
  }
  clock -= lapTime;
  if (chance(0.05)) runId++;
  lapCount++;
  last = lapTime;
  step([lapTime * 0.3, lapTime * 0.3, lapTime * 0.4]);
  clock += within(20, 80);
  return out;
}

/** A lap round a circle, or up a hill, with now and then something wrong */
function plausible(): number[] {
  const n = 2 + pick(chance(0.1) ? 5 : 500);
  const open = chance(0.3);
  const radius = within(100, 900);
  const wrong = pick(8);
  const step = chance(0.8) ? 0.05 : within(0.02, 0.4);
  const swing = within(0, wrong === 1 ? 40 : 6);
  const beat = within(0.2, 2);
  const mean = within(wrong === 2 ? 90 : 20, wrong === 2 ? 130 : 80);
  const speeds = Array.from({ length: n }, (_, k) => (open && wrong !== 3 ? Math.min(mean, k * step * 9) : mean) + swing * Math.sin(beat * k * step));
  let way = 0;
  const ways = speeds.map((v, k) => (way += k === 0 ? 0 : ((v + speeds[k - 1]) / 2) * step));
  const turn = wrong === 4 ? within(0.5, 1) : 1;
  const longer = wrong === 6 ? within(1, 1.3) : 1;
  const r = open ? radius * 5 : way / (2 * Math.PI);
  const data: number[] = [];
  for (let k = 0; k < n; k++) {
    const a = open ? ways[k] / r : (ways[k] / Math.max(1e-9, way)) * 2 * Math.PI * turn;
    const told = speeds[k] * 3.6 * (wrong === 5 ? 1.2 : 1) + (chance(0.02) ? within(-60, 60) : 0);
    data.push(k * step, ways[k] * longer, r * Math.cos(a), within(0, 0.1), r * Math.sin(a), 0, 0, 0, 1, told, 1, 0, 0, 3);
  }
  const vehicle = chance(0.7) ? of(CARS) : undefined;
  return [...textOf(lapPlausibilityProblem(data, { open, vehicle }) ?? ""), sustainedAccelG(data)];
}

function bests(): number[] {
  const list: BestLapSummary[] = Array.from({ length: pick(9) }, () => {
    const vehicle = of(CARS);
    const modCar = of(MOD_CARS);
    const version = pick(3);
    return {
      trackId: chance(0.7) ? "a" : "b",
      vehicle,
      ...(modCar ? { modCar } : {}),
      lapTimeMs: 60000 + pick(5),
      ...(version > 0 ? { physicsVersion: version === 1 ? lapPhysicsVersion(vehicle, "a") : 3 } : {}),
      recordedAt: 0,
    };
  });
  const vehicle = chance(0.8) ? of(CARS) : null;
  const modCar = of(MOD_CARS);
  const best = bestLapForCircuit(list, "a", vehicle, modCar);
  const out = best ? [best.lapTimeMs, ...textOf(best.vehicle), Number(best.forCurrentCar), Number(best.legacyPhysics)] : [-1];
  for (const one of bestLapsByVehicleForCircuit(list, "a")) out.push(one.lapTimeMs, ...textOf(one.vehicle), Number(one.legacyPhysics));
  return out;
}

const PRO_CARS = ["vw-scirocco-gtx", "nissan-r33-jgtc", "nissan-r32-jtcc"] as const;
function assists(): number[] {
  const vehicle = of(PRO_CARS);
  const preset = of(ASSISTS);
  const tcLevel = pick(3);
  const absLevel = pick(3);
  return textOf(effectiveLapAssists({ preset, vehicle, tcLevel, absLevel } as never));
}

printFingerprints("lap-recording-reference.ts", 1500, { recordings, plausible, bests, assists });
