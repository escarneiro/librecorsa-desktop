/**
 * What cars on one circuit do to each other in the web version, for tests/cars_together_test.cpp: the air behind them
 * (`aero-wake.ts`), contacts of two boxes (`resolveCarToCarObbCollision`), the boxes of cars, and drives of several
 * cars that touch and tow each other on the Test Pad. In those the web's own `AiOpponentField.resolveContacts` parts
 * the cars, called on a field made up of just them. Each is driven once by a made-up driver that aims at a place on the
 * road, or by the car's autopilot; what the first did with the wheel and the pedals is kept, and the port repeats it.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/cars-together-reference.ts > native/tests/cars_together_reference.json
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { evaluateAeroWakeDeficit, type WakeEmitterCar } from "../../src/lib/sim/aero-wake";
import { AiOpponentField } from "../../src/lib/sim/ai-opponents";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { contactBoxOfOutline } from "../../src/lib/sim/contact-box";
import { type CarSimProfile, F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { TrackEnvironment } from "../../src/lib/sim/track-environment";
import { DEFAULT_TRACK_EVOLUTION_SAMPLE, resolveCarToCarObbCollision, type RigidBodyCollisionCar } from "../../src/lib/sim/track-evolution";
import type { WeatherPresetId } from "../../src/lib/sim/weather";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import type { ControlInputs } from "../../src/types/f1";

const DT = 0.002;
const CHUNK = 250;
const CARS: Record<string, CarSimProfile> = { "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE, "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE, "nissan-r32-jtcc": NISSAN_R32_SIM_PROFILE };
const [VW, R33, R32] = Object.keys(CARS);

/** mulberry32 */
function random(seed: number) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const dice = random(87);
const from = (a: number, b: number) => a + (b - a) * dice();
const pick = <T>(of: readonly T[]): T => of[Math.floor(dice() * of.length)];

// As `Hash` in tests/cars_together_test.cpp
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

// --- The air

const wakeOf = (me: WakeEmitterCar, cars: WakeEmitterCar[], own: number, length: number, wetness: number) => {
  const w = evaluateAeroWakeDeficit(me.sMeters, me.lateralOffsetM, me.speedMs, cars, length, 0, own, wetness);
  return [w.dragMultiplier, w.frontDownforceMultiplier, w.rearDownforceMultiplier, w.sprayIntensity ?? 0];
};
function wakes() {
  const out: unknown[] = [];
  const row = (c: WakeEmitterCar) => [c.sMeters, c.lateralOffsetM, c.speedMs];
  const add = (me: WakeEmitterCar, cars: WakeEmitterCar[], own: number, length: number, wetness: number) =>
    out.push({ me: row(me), cars: cars.map(row), length, wetness, is: wakeOf(me, cars, own, length, wetness) });
  for (let i = 0; i < 500; i++) {
    const length = from(400, 7000);
    const me = { sMeters: from(0, length), lateralOffsetM: from(-6, 6), speedMs: from(5, 90) };
    // Some alongside, some just ahead over the line, some out of reach
    const near = pick([4, 12, 40, 140]);
    const cars = Array.from({ length: Math.floor(from(0, 6)) }, () => ({ sMeters: (me.sMeters + from(-0.1, 1) * near + length) % length, lateralOffsetM: me.lateralOffsetM + from(-1, 1) * pick([0.2, 1.5, 5]), speedMs: from(6, 95) }));
    const own = cars.length && dice() < 0.5 ? Math.floor(dice() * cars.length) : -1;
    if (own >= 0) cars[own] = me;
    add(me, cars, own, length, pick([0, 0, 0.4, 1, from(0, 1), 1.3]));
  }
  // At the edges of its rules: how near, how far, how slow
  const lead = (ahead: number, speed = 60, aside = 0) => ({ sMeters: ahead, lateralOffsetM: aside, speedMs: speed });
  const me = { sMeters: 0, lateralOffsetM: 0, speedMs: 60 };
  for (const ahead of [2.1, 2.2, 2.3, 5.9, 6, 6.1, 7.9, 8, 8.1, 129.9, 130, 130.1]) add(me, [lead(ahead)], -1, 5000, 1);
  for (const speed of [9.9, 10, 10.1, 11, 12, 13, 20, 21, 60, 62, 67, 68, 70, 90]) add(me, [lead(9, speed)], -1, 5000, 1);
  for (const speed of [7.9, 8, 8.1]) add({ ...me, speedMs: speed }, [lead(9)], -1, 5000, 1);
  for (const aside of [2.5, 3, 3.5, 3.6, 3.7, 3.8, 4, 4.3, 4.4, 4.5, 4.6]) add(me, [lead(9, 60, aside)], -1, 5000, 1);
  // Many ahead: no more than so much
  add(me, [6, 8, 10, 12, 15].map((a) => lead(a, 90)), -1, 5000, 0.7);
  add(me, [6, 8, 10, 12, 15].map((a) => lead(a, 90)), -1, 0, 0.7);
  return out;
}

// --- Contacts of two boxes

const NAMES = ["x", "y", "z", "fwdX", "fwdZ", "vx", "vz", "yawRateRadS", "massKg", "yawInertiaKgM2", "halfLengthM", "halfWidthM", "centreAheadM"] as const;
function contacts() {
  const out: unknown[] = [];
  const add = (a: RigidBodyCollisionCar, b: RigidBodyCollisionCar, how?: [number, number]) => {
    const r = how ? resolveCarToCarObbCollision(a, b, ...how) : resolveCarToCarObbCollision(a, b);
    const row = (c: RigidBodyCollisionCar) => NAMES.map((n) => c[n] ?? 0);
    out.push({ a: row(a), b: row(b), ...(how ? { how } : {}), is: r.collided ? [r.penetrationM, r.nx, r.nz, r.impactSpeedMs, r.contactX, r.contactZ, ...r.posDeltaA, ...r.velDeltaA, r.yawDeltaA, ...r.posDeltaB, ...r.velDeltaB, r.yawDeltaB] : null });
  };
  const car = (at: [number, number], yaw: number, v: number): RigidBodyCollisionCar => ({
    x: at[0], y: from(-0.2, 0.2), z: at[1], fwdX: Math.sin(yaw), fwdZ: Math.cos(yaw), vx: Math.sin(yaw) * v + from(-2, 2), vz: Math.cos(yaw) * v + from(-2, 2), yawRateRadS: from(-1.5, 1.5),
    massKg: from(600, 1700), yawInertiaKgM2: from(700, 2600), halfLengthM: from(1.7, 2.7), halfWidthM: from(0.7, 1.05), centreAheadM: from(-0.4, 0.4),
  });
  for (let i = 0; i < 700; i++) {
    const at: [number, number] = [from(-3000, 3000), from(-3000, 3000)];
    const yaw = from(-Math.PI, Math.PI);
    const near = pick([1, 2.5, 4, 5.5]);
    const aim = from(-Math.PI, Math.PI);
    // Mostly the same way, as in a race
    const other = dice() < 0.6 ? yaw + from(-0.3, 0.3) : from(-Math.PI, Math.PI);
    add(car(at, yaw, from(0, 80)), car([at[0] + near * Math.sin(aim), at[1] + near * Math.cos(aim)], other, from(0, 80)), dice() < 0.2 ? [from(0, 1), from(0, 1)] : undefined);
  }
  const plain = (x: number, z: number, v: number, more: Partial<RigidBodyCollisionCar> = {}): RigidBodyCollisionCar => ({ x, y: 0, z, fwdX: 0, fwdZ: 1, vx: 0, vz: v, yawRateRadS: 0, massKg: 1000, yawInertiaKgM2: 1500, halfLengthM: 2, halfWidthM: 1, centreAheadM: 0, ...more });
  // One over the other, straight on without sliding, parting, just touching, inside each other, light, and no numbers
  for (const y of [1.3, 1.4, 1.5, -1.5]) add(plain(0, 0, 10), plain(0, 3.9, 0, { y }));
  for (const [x, z, v] of [[0, 3.9, 10], [0, 3.9, -10], [0, 4, 10], [0, 3.999, 10], [1.99, 0, 0], [2, 0, 0], [0.4, 0.1, 5], [0, 0, 5], [-1.9, 0.5, 20], [1.5, 3.5, 10], [-1.5, 3.5, 10]] as const) add(plain(0, 0, v), plain(x, z, 0));
  add(plain(0, 0, 10, { massKg: 50, yawInertiaKgM2: 20 }), plain(0.5, 3.9, 0, { massKg: 90, yawInertiaKgM2: 99 }));
  add(plain(0, 0, 10, { fwdX: 0, fwdZ: 0 }), plain(0.5, 1, 0));
  add(plain(0, 0, 10, { fwdX: 0, fwdZ: 1.1 }), plain(0.5, 3.9, 0));
  return out;
}

/** What the field lets one contact do to a car: made-up cars, some very light beside the other and very fast */
function held() {
  const out: unknown[] = [];
  const car = (at: [number, number], yaw: number, speed: number, mass: number) => {
    const q = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 1, 0), yaw);
    const got: number[][] = [];
    const box = { halfLengthM: from(1.7, 2.6), halfWidthM: from(0.7, 1), centreAheadM: from(-0.3, 0.3) };
    const sim = {
      worldPosition: new THREE.Vector3(at[0], 0, at[1]), worldQuaternion: q, vxMs: speed, vyMs: from(-3, 3), yawRateRadS: from(-1, 1), sMeters: 0, lateralOffsetM: 0,
      contactBox: { ...box, reachM: Math.hypot(box.halfLengthM + Math.abs(box.centreAheadM), box.halfWidthM) }, contactMassKg: mass, contactYawInertiaKgM2: mass * from(1.2, 1.7),
      telemetry: { brake: 0 }, applyRigidBodyCollision: (...by: number[]) => void got.push(by),
    };
    // As the field makes its box of it
    let fx = 2 * (q.x * q.z + q.w * q.y);
    let fz = 1 - 2 * (q.x * q.x + q.y * q.y);
    const size = Math.hypot(fx, fz) || 1;
    fx /= size;
    fz /= size;
    const row = [at[0], 0, at[1], fx, fz, sim.vxMs * fx + sim.vyMs * fz, sim.vxMs * fz - sim.vyMs * fx, -sim.yawRateRadS, mass, sim.contactYawInertiaKgM2, box.halfLengthM, box.halfWidthM, box.centreAheadM];
    return { sim, got, row };
  };
  while (out.length < 200) {
    const yaw = from(-Math.PI, Math.PI);
    const aim = from(-Math.PI, Math.PI);
    const near = from(1, 4);
    const a = car([0, 0], yaw, from(0, 90), pick([150, 700, 1200, 9000]));
    const b = car([near * Math.sin(aim), near * Math.cos(aim)], pick([yaw + from(-0.3, 0.3), from(-Math.PI, Math.PI)]), from(-20, 90), pick([150, 700, 1200, 9000]));
    const field = Object.assign(Object.create(AiOpponentField.prototype), {
      track: getActiveTrackData(), room: null, raceTimeS: 0, firstTouch: new Map(), contactAt: new Map(), incidents: [],
      cars: [a, b].map(({ sim }, i) => ({ sim, code: `C${i}`, isPlayer: false, stats: { contacts: 0 }, removed: false, pitRun: null, control: null, damage: { registerImpact: () => null } })),
    }) as { resolveContacts(): void };
    field.resolveContacts();
    if (a.got.length) out.push({ a: a.row, b: b.row, is: [a.got[0], b.got[0]] });
  }
  return out;
}

// --- Drives of several cars

type Point = [number, number];
interface Driven {
  car: string;
  /** Placed at first: metres along the lap, right of the middle, m/s */
  at: [number, number, number];
  /** Where on the road it aims at, metres right of the middle by the time (s), and how fast (m/s) */
  aims?: Point[];
  speed?: Point[];
  /** Its own autopilot drives, at this pace */
  autopilot?: number;
  /** The steering wheel held at a place from a time on, whatever it aims at */
  flings?: Point[];
  /** Nobody can touch it between these times */
  away?: [number, number];
}
interface Together {
  name: string;
  seconds: number;
  weather?: WeatherPresetId;
  cars: Driven[];
}
/** Straight between the points, and level before and after them */
function courseAt(of: Point[], t: number, near: { i: number } = { i: 0 }): number {
  while (near.i < of.length && of[near.i][0] <= t) near.i++;
  if (near.i === 0) return of[0][1];
  if (near.i === of.length) return of[of.length - 1][1];
  const [a, x] = of[near.i - 1];
  const [b, y] = of[near.i];
  return x + (y - x) * ((t - a) / (b - a));
}

interface Resolves {
  resolveContacts(): void;
}

function drive(d: Together) {
  const track = getActiveTrackData();
  const L = track.totalLengthM;
  const realism = { tyreWearScale: 1, thermalGripScale: 1, wetSeverity: 1, fuelUse: false, coldGarageStart: true };
  const rows = d.cars.map((c, i) => {
    const sim = new F12026CarSim(track, null, CARS[c.car]);
    sim.autoGearbox = true;
    sim.autoClutch = true;
    sim.setSimRealism(realism);
    // Each in weather of its own, as the port's cars have it so far: a field's cars will share it
    const env = d.weather ? new TrackEnvironment(track, { weather: d.weather, timeOfDay: "midday", timeScale: 1, seed: 3 }) : null;
    if (env) {
      env.setSimRealism(realism);
      sim.aiAutoTyres = false;
      const feel = sim.setTrackEvolutionSample.bind(sim);
      sim.setTrackEvolutionSample = () => feel({ ...DEFAULT_TRACK_EVOLUTION_SAMPLE, trackTempC: env.weather.trackTempC });
    }
    sim.aiPaceScale = c.autopilot ?? 0.8;
    sim.aiSelfRecovery = true;
    sim.aiAutopilot = c.autopilot !== undefined;
    sim.resetToStartGrid(false);
    sim.teleportToDistance(c.at[0], c.at[2], c.at[1]);
    const given: Record<"steer" | "throttle" | "brake", Point[]> = { steer: [[0, 0]], throttle: [[0, 0]], brake: [[0, 0]] };
    /** What the contact told its driver and its bodywork */
    const told: { knocks: boolean[]; hits: number[][] } = { knocks: [], hits: [] };
    const inField = {
      sim, ai: sim, code: `C${i}`, isPlayer: false, remote: false, removed: false, pitRun: null as unknown, contact: false,
      stats: { contacts: 0 },
      control: { knock: (_: unknown, hard: boolean) => void told.knocks.push(hard) },
      damage: { registerImpact: (h: { localX: number; localZ: number; speedMs: number }) => (told.hits.push([h.localX, h.localZ, h.speedMs]), null) },
    };
    return { c, sim, env, given, told, inField, at: { steer: { i: 0 }, throttle: { i: 0 }, brake: { i: 0 } } };
  });
  const incidents: Record<string, number | string>[] = [];
  const field = Object.assign(Object.create(AiOpponentField.prototype), {
    track, room: null, cars: rows.map((r) => r.inField), raceTimeS: 0, firstTouch: new Map(), contactAt: new Map(), incidents, controlState: () => ({}),
  }) as Resolves & { raceTimeS: number };

  const decide = (r: (typeof rows)[number], now: number) => {
    const v = r.sim.vehicle;
    const speed = r.sim.vxMs;
    const ahead = 7 + 0.35 * Math.abs(speed);
    const at = track.getSampleAtDistance((r.sim.sMeters + ahead) % L);
    const aside = courseAt(r.c.aims!, now + ahead / Math.max(5, speed));
    const f = new THREE.Vector3(0, 0, 1).applyQuaternion(v.quaternion);
    const dx = at.position.x + at.binormal.x * aside - v.position.x;
    const dz = at.position.z + at.binormal.z * aside - v.position.z;
    const right = dx * -f.z + dz * f.x;
    const fling = r.c.flings?.findLast(([from]) => now >= from)?.[1];
    const steer = fling !== undefined && !Number.isNaN(fling) ? fling : Math.max(-0.8, Math.min(0.8, Math.atan((2 * 2.6 * right) / (dx * dx + dz * dz)) / 0.55));
    const over = speed - courseAt(r.c.speed!, now);
    r.given.steer.push([now + 0.1, steer]);
    r.given.throttle.push([now + 0.1, over < 0 ? Math.min(1, -over * 0.5) : 0]);
    r.given.brake.push([now + 0.1, over > 0.5 ? Math.min(1, over * 0.25) : 0]);
  };

  const hash = new Hash();
  const hashes: string[] = [];
  const touches: unknown[] = [];
  const seen = { touching: 0, spray: 0, drag: 1, most: 0, wide: 0 };
  for (let k = 0; k * DT < d.seconds; k++) {
    const now = k * DT;
    // The air of all of them as they stand, before any moves
    const cars = rows.map((r) => ({ sMeters: r.sim.sMeters, lateralOffsetM: r.sim.lateralOffsetM, speedMs: r.sim.vxMs }));
    rows.forEach((r, i) => {
      r.env?.update(DT, [r.sim]);
      const wake = evaluateAeroWakeDeficit(cars[i].sMeters, cars[i].lateralOffsetM, cars[i].speedMs, cars, L, 0, i, r.env?.weatherSampleFor(r.sim)?.wetness ?? 0);
      r.sim.setAeroWakeState(wake);
      seen.spray = Math.max(seen.spray, wake.sprayIntensity ?? 0);
      seen.drag = Math.min(seen.drag, wake.dragMultiplier);
    });
    for (const r of rows) {
      if (r.c.autopilot === undefined && now >= r.given.steer[r.given.steer.length - 1][0]) decide(r, now);
      const g = r.given;
      r.sim.step(DT, { throttle: courseAt(g.throttle, now, r.at.throttle), brake: courseAt(g.brake, now, r.at.brake), analogSteer: courseAt(g.steer, now, r.at.steer), steerLeft: 0, steerRight: 0, clutch: 0, clutchBound: false, steerRim: false } as unknown as ControlInputs);
      r.inField.pitRun = r.c.away && now >= r.c.away[0] && now < r.c.away[1] ? {} : null;
      r.told.knocks.length = r.told.hits.length = 0;
      r.inField.contact = false;
    }
    field.raceTimeS = (k + 1) * DT;
    incidents.length = 0;
    field.resolveContacts();
    if (rows.some((r) => r.inField.contact)) seen.touching++;
    for (const i of incidents) {
      seen.most = Math.max(seen.most, i.impactMs as number);
      for (const y of [Number((i.a as string).slice(1)), Number((i.b as string).slice(1)), i.impactMs, i.dsM, i.aLatM, i.bLatM, i.aLatSpeedMs, i.bLatSpeedMs]) hash.add(y as number);
      if (touches.length === 0 || (touches[touches.length - 1] as { at: number }).at < now - 0.3) touches.push({ at: now, ...i });
    }
    for (const r of rows) {
      for (const hard of r.told.knocks) hash.add(hard ? 1 : 0);
      for (const h of r.told.hits) for (const y of h) hash.add(y);
      const v = r.sim.vehicle;
      for (const of of ["position", "velocity", "angularVelocity"] as const) for (const axis of ["x", "y", "z"] as const) hash.add(v[of][axis]);
      for (const axis of ["x", "y", "z", "w"] as const) hash.add(v.quaternion[axis]);
      for (const w of v.wheels) for (const name of ["omega", "fz", "surfaceTempC"] as const) hash.add(w[name]);
      for (const w of v.wheels) hash.add(w.brakeDisc.surfaceTempC);
      for (const y of [r.sim.sMeters, r.sim.lateralOffsetM, r.sim.vxMs, r.sim.vyMs, r.sim.yawRateRadS, r.sim.telemetry.currentLapTimeMs, Number(r.sim.telemetry.offTrack), r.sim.towBrakeLossMs2()]) hash.add(y);
      seen.wide = Math.max(seen.wide, Math.abs(r.sim.yawRateRadS));
    }
    if ((k + 1) % CHUNK === 0) hashes.push(hash.text);
  }
  console.error(`${d.name}: ${touches.length} contacts, touching for ${(seen.touching * DT).toFixed(2)} s, at most ${seen.most.toFixed(1)} m/s; least drag ${seen.drag.toFixed(3)}, spray ${seen.spray.toFixed(2)}, turning ${seen.wide.toFixed(1)} rad/s; ends ${rows.map((r) => `${r.sim.sMeters.toFixed(0)} m ${r.sim.lateralOffsetM.toFixed(1)} ${(r.sim.vxMs * 3.6).toFixed(0)} km/h`).join(", ")}`);
  return { name: d.name, seconds: d.seconds, ...(d.weather ? { weather: d.weather } : {}), cars: rows.map((r) => ({ car: r.c.car, at: r.c.at, ...(r.c.autopilot !== undefined ? { autopilot: r.c.autopilot } : { given: r.given }), ...(r.c.away ? { away: r.c.away } : {}) })), contacts: touches.length, hashes };
}

const steady = (y: number): Point[] => [[0, y]];
// The straight goes from 1575 m over the line (1800 m) to 280 m
const DRIVES: Together[] = [
  { name: "in the tow, then past", seconds: 9, cars: [{ car: R33, at: [1602, 0, 38], aims: steady(0), speed: steady(80) }, { car: VW, at: [1590, 0.2, 39], aims: [[0, 0.2], [5, 0.2], [7, 3.2]], speed: steady(90) }] },
  { name: "three in a line, then slowly round the corner", seconds: 14, cars: [{ car: R32, at: [1640, -0.5, 42], aims: steady(-0.5), speed: [[0, 80], [5, 80], [7, 14]] }, { car: R33, at: [1622, 0, 42], aims: steady(0), speed: [[0, 80], [5, 80], [7, 13]] }, { car: VW, at: [1608, 0, 42], aims: steady(0.3), speed: [[0, 80], [4.8, 80], [7, 14]] }] },
  { name: "into the back of one that brakes", seconds: 8, cars: [{ car: VW, at: [1640, 0, 45], aims: steady(0), speed: [[0, 45], [1, 45], [2, 15]] }, { car: R33, at: [1620, 0.4, 48], aims: steady(0.4), speed: [[0, 48], [3, 48], [4, 20]] }] },
  { name: "into one that stands", seconds: 7, cars: [{ car: R32, at: [1700, 0.5, 0], aims: steady(0.5), speed: steady(0) }, { car: R33, at: [1620, 0, 35], aims: steady(0), speed: steady(35) }] },
  { name: "door to door", seconds: 9, cars: [{ car: R33, at: [1600, -1.4, 40], aims: [[0, -1.4], [2, 1.5], [6, 1.5], [7, -3]], speed: steady(44) }, { car: R32, at: [1600.5, 1.4, 40], aims: [[0, 1.4], [2, -1.5], [6, -1.5], [7, 3]], speed: steady(44) }] },
  { name: "a tap that spins it", seconds: 7, cars: [{ car: VW, at: [1640, 0, 45], aims: steady(0), speed: steady(45) }, { car: R33, at: [1636.6, -2, 47], aims: steady(-2), speed: [[0, 50], [1.5, 50], [2.5, 25]], flings: [[0.1, 0.45], [0.8, NaN]] }] },
  { name: "across its bows", seconds: 7, cars: [{ car: R32, at: [1650, -5, 30], aims: steady(-5), speed: steady(30), flings: [[0.4, 0.5], [2.2, NaN]] }, { car: VW, at: [1630, 0, 42], aims: steady(0), speed: steady(42) }] },
  { name: "four in a heap, one untouchable at first", seconds: 9, cars: [{ car: VW, at: [1680, 0, 20], aims: steady(0), speed: steady(12) }, { car: R33, at: [1660, 0.3, 35], aims: steady(0), speed: steady(30) }, { car: R32, at: [1640, -0.4, 42], aims: steady(0), speed: steady(35) }, { car: VW, at: [1671, 0.8, 28], aims: steady(0.4), speed: steady(26), away: [0, 2.5] }] },
  { name: "in heavy rain", seconds: 13, weather: "heavy_rain", cars: [{ car: R33, at: [1630, 0, 35], aims: steady(0), speed: [[0, 45], [6, 45], [8, 12]] }, { car: VW, at: [1612, 0.3, 35], aims: steady(0.3), speed: [[0, 42], [6, 42], [9, 14]] }, { car: R32, at: [1590, -0.6, 35], aims: steady(-0.2), speed: [[0, 47], [6, 47], [9, 12]] }] },
  { name: "autopilots at two paces", seconds: 30, cars: [{ car: VW, at: [120, 0, 30], autopilot: 0.75 }, { car: R33, at: [90, 0, 35], autopilot: 1 }, { car: R32, at: [60, 0, 35], autopilot: 0.95 }] },
];

/** The box around each car's outline, and that of a car whose data has no plan of the body */
const boxes = () =>
  Object.entries(CARS).flatMap(([car, profile]) => {
    const bare = structuredClone(profile) as CarSimProfile;
    delete (bare.config.chassis as { bodyPlan?: unknown }).bodyPlan;
    return [profile, bare].map((p, i) => {
      const b = new F12026CarSim(getActiveTrackData(), null, p).contactBox;
      return { car, plan: i === 0, is: [b.halfLengthM, b.halfWidthM, b.centreAheadM, b.reachM] };
    });
  });

setActiveTrack("test_pad", JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson);
const none = contactBoxOfOutline([]);
process.stdout.write(
  `${JSON.stringify({ madeBy: "native/tools/cars-together-reference.ts", chunk: CHUNK, none: [none.halfLengthM, none.halfWidthM, none.centreAheadM, none.reachM], wakes: wakes(), contacts: contacts(), held: held(), boxes: boxes(), drives: DRIVES.filter((d) => new RegExp(process.env.ONLY ?? "").test(d.name)).map(drive) })}\n`,
);
