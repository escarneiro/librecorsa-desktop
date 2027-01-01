/**
 * What is recorded. Two kinds:
 *  - the bare vehicle (`VehiclePhysics`) on endless flat ground, its inputs given straight to it: what the first steps of
 *    the physics port are checked with, before there is a track, a driver aid or a lap
 *  - the whole car (`F12026CarSim`) on the Test Pad, driven by its autopilot. The inputs the autopilot gave the vehicle
 *    are recorded with it
 *
 * Each has an `expect`, so a scenario that no longer does what it is for (a car that never launched) fails to record.
 */
import { existsSync, readFileSync } from "node:fs";
import path from "node:path";
import { modCarProfile, modDefinitions } from "../../../src/lib/mods/mod-content";
import { validateModManifest } from "../../../src/lib/mods/mod-manifest";
import { F12026CarSim, type CarSimProfile } from "../../../src/lib/sim/f12026-car/F12026CarSim";
import { FlatGroundQuery } from "../../../src/lib/sim/f12026-car/TrackColliderQuery";
import { VehiclePhysics, type VehicleInputs } from "../../../src/lib/sim/f12026-car/VehiclePhysics";
import { PHYSICS_VERSION } from "../../../src/lib/sim/lap-types";
import { getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../../src/lib/track-data";
import { StateReader, type ReadRule } from "./state-reader";
import { columnOf, packTrace, type Trace } from "./trace-format";

const ROOT = path.resolve(__dirname, "../../..");
const CAR_DIR = path.join(ROOT, "test-content/cars/pontiac-bonneville-1958");
const CAR = "bonneville-58 (vw-scirocco-gtx with its physics.json)";
/** One physics step, which is how the game's car steps its vehicle */
const TICK_S = VehiclePhysics.FIXED_DT;
/** Sea-level air, given outright so that the bare vehicle doesn't depend on a circuit's altitude */
const AIR_DENSITY = 1.225;

const readJson = (file: string): unknown => JSON.parse(readFileSync(file, "utf8"));

/** A mod's car's physics, put together as the game does. @param pick its place in the mod, or its model's file there */
function modProfile(folder: string, pick: number | string): CarSimProfile {
  const valid = validateModManifest(readJson(path.join(folder, "mod.json")), modDefinitions());
  if (!valid.ok) throw new Error(`mod.json: ${valid.errors.join("; ")}`);
  const car = typeof pick === "number" ? valid.manifest.cars?.[pick] : valid.manifest.cars?.find((c) => c.model === pick);
  if (!car || typeof car.physics === "string") throw new Error("mod.json has no car with its own physics");
  const result = modCarProfile(valid.manifest, car, readJson(path.join(folder, car.physics.file)), undefined);
  if (!result.ok) throw new Error(result.errors.join("; "));
  return result.profile;
}

/** The 1958 Bonneville's */
export const bonnevilleProfile = (): CarSimProfile => modProfile(CAR_DIR, 0);

/** That of the mod car with this model */
export function profileOf(model: string): CarSimProfile {
  for (let folder = path.dirname(path.resolve(model)); folder !== path.dirname(folder); folder = path.dirname(folder))
    if (existsSync(path.join(folder, "mod.json"))) return modProfile(folder, path.relative(folder, path.resolve(model)));
  throw new Error(`${model} is in no mod`);
}

// ---- What is read from the vehicle

const VEHICLE_RULE: ReadRule = {
  // Read on their own below, or a queue that grows with time (the force feedback's samples)
  skip: new Set(["wheels", "telemetry", "ffbSubframeSamples"]),
  enter: new Set(["diffSettings", "staticToeRad", "brakeDuctScale", "coolingSteps", "realism", "aeroWake", "trackEvolution"]),
};
const WHEEL_RULE: ReadRule = {
  // The 16-sector tread grids would be a third of the file; their effect shows in the flat spot fields
  skip: new Set(["props", "source", "circumferentialTempsC", "circumferentialWear"]),
  enter: new Set(["ground", "kerbHit", "brakeDisc"]),
};
/** Telemetry that isn't a copy of a field read elsewhere */
const TELEMETRY = ["lonG", "latG", "clutchEngagement", "clutchSlip", "downforceN", "dragN", "aeroHeightFront", "aeroHeightRear", "AERO_BALANCE", "LSD_LOCKING_TORQUE", "ffbTorqueNorm"] as const;

export function readVehicle(reader: StateReader, v: VehiclePhysics, lastInputs: () => VehicleInputs | null, skip: string[] = []): void {
  const input = (name: keyof VehicleInputs) => reader.value(`input.${name}`, () => lastInputs()?.[name]);
  for (const name of ["throttle", "brake", "steer", "ignitionCut", "clutch", "handbrake", "shiftUp", "shiftDown", "neutral", "selectGear", "drs"] as const) input(name);
  for (let i = 0; i < 4; i++) reader.value(`input.brakeWheelScale[${i}]`, () => lastInputs()?.brakeWheelScale?.[i]);
  reader.fields("vehicle", v, { ...VEHICLE_RULE, skip: new Set([...VEHICLE_RULE.skip, ...skip]) });
  for (const w of v.wheels) reader.fields(`wheel.${w.name}`, w, WHEEL_RULE);
  for (const name of TELEMETRY) reader.value(`telemetry.${name}`, () => v.telemetry[name]);
}

// ---- Recording

class Recording {
  readonly strings: string[] = [];
  readonly readers: StateReader[] = [];
  private readonly rows: Float64Array[] = [];

  reader(): StateReader {
    const r = new StateReader(this.strings);
    this.readers.push(r);
    return r;
  }

  /** A row with the values of `reader` in their place; the others' are filled in by `fill` */
  begin(): Float64Array {
    const row = new Float64Array(this.readers.reduce((n, r) => n + r.columns.length, 0));
    this.rows.push(row);
    return row;
  }

  fill(row: Float64Array, reader: StateReader): void {
    let at = 0;
    for (const r of this.readers) {
      if (r === reader) return r.read(row, at);
      at += r.columns.length;
    }
  }

  trace(about: { scenario: string; description: string; ground: string }): Trace {
    const info = { ...about, car: CAR, tickS: TICK_S, physicsVersion: PHYSICS_VERSION, node: process.versions.node, v8: process.versions.v8 };
    return packTrace(info, this.readers.flatMap((r) => r.columns), this.rows, this.strings);
  }
}

export interface Scenario {
  name: string;
  description: string;
  record(): Trace;
  /** Why the trace isn't what it is meant to be, or null; `summary` is a line for the person recording */
  expect(trace: Trace): { problem: string | null; summary: string };
}

interface VehicleScenario {
  name: string;
  description: string;
  startKmh: number;
  durationS: number;
  /** Changes the placed car before the first row */
  prepare?(v: VehiclePhysics): void;
  drive(tS: number, v: VehiclePhysics): VehicleInputs;
  expect: Scenario["expect"];
}

const vehicleScenario = (s: VehicleScenario): Scenario => ({
  name: s.name,
  description: s.description,
  expect: s.expect,
  record() {
    const vehicle = new VehiclePhysics({ ground: new FlatGroundQuery(0), config: structuredClone(bonnevilleProfile().config), airDensity: AIR_DENSITY });
    vehicle.reset(0, 0, 0, s.startKmh / 3.6);
    s.prepare?.(vehicle);
    let inputs: VehicleInputs | null = null;
    const rec = new Recording();
    const reader = rec.reader();
    readVehicle(reader, vehicle, () => inputs);
    rec.fill(rec.begin(), reader);
    const ticks = Math.round(s.durationS / TICK_S);
    for (let k = 0; k < ticks; k++) {
      inputs = s.drive(k * TICK_S, vehicle);
      vehicle.step(TICK_S, inputs);
      rec.fill(rec.begin(), reader);
    }
    return rec.trace({ scenario: s.name, description: s.description, ground: "flat at height 0, road" });
  },
});

// ---- The bare vehicle on flat ground

const ramp = (t: number, from: number, seconds: number): number => Math.min(1, Math.max(0, (t - from) / seconds));
const last = (a: Float64Array): number => a[a.length - 1];
const speedKmh = (t: Trace): Float64Array => {
  const x = columnOf(t, "vehicle.velocity.x");
  const z = columnOf(t, "vehicle.velocity.z");
  return x.map((vx, i) => Math.hypot(vx, z[i]) * 3.6);
};

const DROP_M = 0.05;

const drop = vehicleScenario({
  name: "drop",
  description: `At rest on its brakes, the body lifted ${DROP_M * 1000} mm off its settled height and let go: springs, dampers and tyres alone`,
  startKmh: 0,
  durationS: 4,
  prepare: (v) => void (v.position.y += DROP_M),
  drive: () => ({ throttle: 0, brake: 1, steer: 0 }),
  expect(t) {
    const y = columnOf(t, "vehicle.position.y");
    const settled = y[0] - DROP_M;
    const offMm = (last(y) - settled) * 1000;
    const dipMm = (Math.min(...y) - settled) * 1000;
    return { problem: Math.abs(offMm) > 2 ? "the body didn't come back to its height" : dipMm > -1 ? "the body never bounced" : null, summary: `dips ${(-dipMm).toFixed(1)} mm, ends ${offMm.toFixed(2)} mm off` };
  },
});

const launch = vehicleScenario({
  name: "launch",
  description: "Half a second on the brakes, then full throttle from rest, straight on, with the automatic gearbox",
  startKmh: 0,
  durationS: 16,
  drive: (t) => (t < 0.5 ? { throttle: 0, brake: 1, steer: 0 } : { throttle: 1, brake: 0, steer: 0 }),
  expect(t) {
    const v = speedKmh(t);
    const at100 = v.findIndex((x) => x >= 100);
    const gear = Math.max(...columnOf(t, "vehicle.gear"));
    return { problem: at100 < 0 ? "never reached 100 km/h" : gear < 2 ? "never changed up" : null, summary: `100 km/h after ${(at100 * TICK_S - 0.5).toFixed(2)} s, ${last(v).toFixed(0)} km/h in gear ${gear} at the end` };
  },
});

const braking = vehicleScenario({
  name: "braking",
  description: "From 120 km/h off the throttle: braking on 40 % pedal, then full pedal without ABS, to a standstill",
  startKmh: 120,
  durationS: 8,
  drive: (t) => ({ throttle: 0, brake: 0.4 * ramp(t, 0.5, 0.2) + 0.6 * ramp(t, 1.5, 0.1), steer: 0 }),
  expect(t) {
    const v = speedKmh(t);
    const stop = v.findIndex((x) => x < 0.5);
    const omega = columnOf(t, "wheel.LF.omega");
    const locked = omega.some((w, i) => v[i] > 20 && Math.abs(w) < 1);
    return { problem: stop < 0 ? "never stopped" : !locked ? "the front wheels never locked" : null, summary: `stops after ${(stop * TICK_S).toFixed(2)} s, front wheels locked on the way` };
  },
});

const CORNER_KMH = 70;

const corner = vehicleScenario({
  name: "corner",
  description: `A steady right-hander at ${CORNER_KMH} km/h: steering wound on over a second and held, the throttle keeping the speed`,
  startKmh: CORNER_KMH,
  durationS: 14,
  drive: (t, v) => ({ throttle: Math.min(1, Math.max(0, 0.2 + 0.25 * (CORNER_KMH / 3.6 - v.speedMs))), brake: 0, steer: 0.14 * ramp(t, 1, 1) }),
  expect(t) {
    const latG = columnOf(t, "telemetry.latG").slice(-Math.round(2 / TICK_S));
    const g = Math.abs(latG.reduce((a, b) => a + b, 0) / latG.length);
    const spread = Math.max(...latG) - Math.min(...latG);
    return { problem: g < 0.3 ? "hardly cornering" : spread > 0.1 ? "never steady" : null, summary: `${g.toFixed(2)} g at ${last(speedKmh(t)).toFixed(0)} km/h, within ${spread.toFixed(3)} g over the last 2 s` };
  },
});

// ---- The whole car on the Test Pad

const TRACK_ID = "test_pad";
/** A standing start, the whole first lap and a second past the line; far more than the car needs */
const LAP_LIMIT_S = 240;

const lap: Scenario = {
  name: "test-pad-lap",
  description: "The Test Pad on the autopilot: from the first grid slot through a whole timed lap, then one second more",
  record() {
    setActiveTrack(TRACK_ID, readJson(path.join(ROOT, `test-content/tracks/${TRACK_ID}/track_data.json`)) as RawTrackJson);
    const sim = new F12026CarSim(getActiveTrackData(1200), null, bonnevilleProfile());
    sim.resetToStartGrid(false);
    sim.aiAutopilot = true;

    let inputs: VehicleInputs | null = null;
    const rec = new Recording();
    const vehicleReader = rec.reader();
    readVehicle(vehicleReader, sim.vehicle, () => inputs);
    const simReader = rec.reader();
    for (const name of ["sMeters", "lateralOffsetM", "vxMs", "vyMs", "yawRateRadS", "steerAngleNorm", "wheelRotationRad"] as const) simReader.value(`sim.${name}`, () => sim[name]);
    for (const axis of ["x", "y", "z"] as const) simReader.value(`sim.worldPosition.${axis}`, () => sim.worldPosition[axis]);
    for (const axis of ["x", "y", "z", "w"] as const) simReader.value(`sim.worldQuaternion.${axis}`, () => sim.worldQuaternion[axis]);
    for (const name of ["lapCount", "currentLapTimeMs", "lastLapTimeMs", "lapInvalid", "offTrack", "fuelKg", "gear", "rpm", "throttle", "brake"] as const) simReader.value(`sim.${name}`, () => sim.telemetry[name]);

    const first = rec.begin();
    rec.fill(first, vehicleReader);
    rec.fill(first, simReader);

    // The vehicle is read straight after its own step: the car goes on to change it (burnt fuel) for the next one
    let steps = 0;
    const step = sim.vehicle.step.bind(sim.vehicle);
    let row = first;
    sim.vehicle.step = (dt, vin) => {
      inputs = vin;
      step(dt, vin);
      rec.fill(row, vehicleReader);
      steps++;
    };
    let afterLap = Math.round(1 / TICK_S);
    for (let k = 1; k * TICK_S <= LAP_LIMIT_S && afterLap > 0; k++) {
      row = rec.begin();
      sim.step(TICK_S, {});
      if (steps !== k) throw new Error(`${steps} vehicle steps after ${k} ticks: rows and steps are out of line`);
      rec.fill(row, simReader);
      if (sim.telemetry.lastLapTimeMs !== null) afterLap--;
    }
    return rec.trace({ scenario: lap.name, description: lap.description, ground: `${TRACK_ID}, from its track samples` });
  },
  expect(t) {
    const lapMs = last(columnOf(t, "sim.lastLapTimeMs"));
    const off = columnOf(t, "sim.offTrack").filter((x) => x === 1).length;
    return { problem: !(lapMs > 0) ? "no lap completed" : off > 0 ? `off the track for ${off} ticks` : null, summary: `lap in ${(lapMs / 1000).toFixed(3)} s, top speed ${Math.max(...speedKmh(t)).toFixed(0)} km/h` };
  },
};

export const SCENARIOS: readonly Scenario[] = [drop, launch, braking, corner, lap];
