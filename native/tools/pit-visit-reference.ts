/**
 * Whole visits to the pits as the web's `drive-session.ts` runs them, for tests/pit_visit_test.cpp: the stop manager, the
 * limiter, the car, the watch for a car that cannot move and the tow, one after another in its order, in steps of 2 ms.
 *
 * A made-up driver follows the guide into the box (`buildPitGuidePath`), waits for the crew and leaves; or stands in
 * the grass and calls the tow. Driven once; what it did with the wheel and the pedals is kept, and the port repeats it.
 *
 * With `damage`, barriers and made-up hits break the car as in practice with that setting (`PlayerDamageFeed`), and the
 * crew or the tow repairs it. A wrecked car starts a new run with a flying lap.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/pit-visit-reference.ts > native/tests/pit_visit_reference.json
 * For a circuit of one's own (never commit what comes of a mod):
 *   CIRCUIT=path/to/track_data.json MODEL=path/to.glb [SPEED=m/s] [TOW_FROM=m] npx tsx native/tools/pit-visit-reference.ts > that.json
 */
import { readFileSync } from "node:fs";
import path from "node:path";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { CarDamage, type DamageLevel } from "../../src/lib/sim/car-damage";
import { TowToPit, towPlan } from "../../src/lib/sim/car-recovery";
import { F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { ImmobileCarDetector } from "../../src/lib/sim/immobile-car";
import { pitBoxIndex } from "../../src/lib/sim/pit/ai-pit";
import { buildPitGuidePath } from "../../src/lib/sim/pit/pit-guide";
import { PitStopManager, repairS } from "../../src/lib/sim/pit/pit-stop";
import { damageStatusOf, PLAYER_HALF_LENGTH_M, PLAYER_HALF_WIDTH_M, PlayerDamageFeed, repairPlayerDamage } from "../../src/lib/sim/player-damage";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import type { ControlInputs, TireCompound } from "../../src/types/f1";

const DT = 0.002;
const CHUNK = 500;
const PHASES = ["track", "approach", "lane", "box", "servicing", "released"];
const CAUSES = ["stalled", "stuck", "off_road"];
const COMPOUNDS: readonly TireCompound[] = ["soft", "medium", "hard", "intermediate", "wet"];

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

// As `Hash` in tests/pit_visit_test.cpp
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

interface Visit {
  name: string;
  seconds: number;
  seed: number;
  /** Placed before the first step: metres before the guide's start, or beside the lap at `s` */
  from: { beforeGuide: number; speed: number } | { s: number; lateral: number; speed?: number };
  /** Given to the crew at a time */
  orders: { at: number; compound: TireCompound; repair: boolean; boxing: boolean }[];
  /** The limiter's key */
  limiter?: number[];
  /** Held between these times (s) */
  tow?: [number, number];
  /** The brake held down from when to when, which lets go of the tow's control */
  stamps?: [number, number];
  /** The prompt's button */
  askTow?: number;
  /** Drives past the box */
  misses?: boolean;
  /** The Practice damage setting from each time on */
  damage?: { at: number; level: DamageLevel }[];
  /** Made-up hits on it: where on the car (m, + to its left and forward), and how fast (m/s) */
  hits?: { at: number; x: number; z: number; speed: number; wall: boolean }[];
  /** Driven so, not by the made-up driver */
  given?: Record<"steer" | "throttle" | "brake", Point[]>;
}

type Point = [number, number];
/** Straight between the points, and level before and after them */
function courseAt(of: Point[], t: number, from: { i: number }): number {
  while (from.i < of.length && of[from.i][0] <= t) from.i++;
  if (from.i === 0) return of[0][1];
  if (from.i === of.length) return of[of.length - 1][1];
  const [a, x] = of[from.i - 1];
  const [b, y] = of[from.i];
  return x + (y - x) * ((t - a) / (b - a));
}

/** @param root the circuit's model, as the game gives it to the car */
function drive(v: Visit, root: THREE.Object3D | null) {
  const track = getActiveTrackData();
  const lane = track.pitLane ?? null;
  const sim = new F12026CarSim(track, root, VW_SCIROCCO_SIM_PROFILE);
  sim.autoGearbox = true;
  sim.autoClutch = true;
  sim.setSimRealism({ tyreWearScale: 1, thermalGripScale: 1, wetSeverity: 1, fuelUse: false, coldGarageStart: true });
  sim.resetToStartGrid(false);
  const manager = new PitStopManager(lane, sim.tireCompound);
  if (lane) manager.boxIndex = pitBoxIndex(lane, 0, 1);
  const immobile = new ImmobileCarDetector();
  const tow = new TowToPit();
  const guide = buildPitGuidePath(track, lane, manager.box, "f1");
  const L = track.totalLengthM;
  let placed: [number, number, number];
  if ("s" in v.from) placed = [v.from.s, v.from.speed ?? 0, v.from.lateral];
  else {
    const first = guide!.points[0];
    const pr = track.projectWorldToTrack(first.x, first.z);
    placed = [(((pr.s - v.from.beforeGuide) % L) + L) % L, v.from.speed, pr.lateralOffset];
  }
  sim.teleportToDistance(placed[0], placed[1], placed[2], true);

  const chances: number[] = [];
  const dice = random(v.seed);
  const given: Record<"steer" | "throttle" | "brake", Point[]> = v.given ?? { steer: [[0, 0]], throttle: [[0, 0]], brake: [[0, 0]] };
  const at = { steer: { i: 0 }, throttle: { i: 0 }, brake: { i: 0 } };
  const car = sim.vehicle;
  /** Where the driver is along the guide */
  let near = 0;
  let released = false;
  // On the way there (m/s)
  const cruise = Number(process.env.SPEED ?? 19);
  const decide = (now: number) => {
    const speed = sim.telemetry.speedMs;
    const ahead = 6 + 0.4 * Math.abs(speed);
    const { x: px, z: pz } = car.position;
    let [x, z] = [px, pz];
    let wanted = cruise;
    if (lane && guide && manager.box) {
      const spot = lane.nearestLaneM(px, pz);
      const past = released || (v.misses && spot.laneM > manager.box.laneM - 30);
      if (!past) {
        const away = (i: number) => Math.hypot(guide.points[i].x - px, guide.points[i].z - pz);
        for (let i = near; i < Math.min(guide.points.length, near + 30); i++) if (away(i) < away(near)) near = i;
        let to = near;
        while (to < guide.points.length - 1 && away(to) < ahead) to++;
        ({ x, z } = guide.points[to]);
        const box = manager.box;
        const f = new THREE.Vector3(0, 0, 1).applyQuaternion(car.quaternion);
        // Along the guide, and straight for the last of it
        const straight = f.x * (box.x - px) + f.z * (box.z - pz);
        const left = guide.points.length - 1 - near;
        const room = left > 6 ? left * 2 : Math.max(0, straight);
        // The last metres straight on: a target underfoot turns the wheel about
        if (to === guide.points.length - 1) [x, z] = [box.x + Math.sin(box.yawRad) * 8, box.z + Math.cos(box.yawRad) * 8];
        wanted = Math.min(near > guide.joinIndex - 30 ? manager.limitKmh / 3.6 - 0.5 : cruise, Math.sqrt(2 * 3 * Math.max(0, room - 0.2)));
        if (manager.controlsLocked || room < 0.4) wanted = 0;
      } else {
        const p = lane.pointAt(Math.min(lane.lengthM, spot.laneM + ahead));
        [x, z] = [p.x, p.z];
        wanted = manager.limitKmh / 3.6 + 5;
      }
    }
    const f = new THREE.Vector3(0, 0, 1).applyQuaternion(car.quaternion);
    const [dx, dz] = [x - px, z - pz];
    const right = dx * -f.z + dz * f.x;
    const steer = Math.max(-0.9, Math.min(0.9, Math.atan((2 * 2.6 * right) / Math.max(1, dx * dx + dz * dz)) / 0.55));
    const over = speed - wanted;
    given.steer.push([now + 0.1, steer]);
    given.throttle.push([now + 0.1, v.tow || v.askTow ? 0 : over < 0 ? Math.min(0.7, -over * 0.4) : 0]);
    given.brake.push([now + 0.1, v.stamps && now >= v.stamps[0] && now < v.stamps[1] ? 1 : over > 0 ? Math.min(1, over * 0.4) + (wanted === 0 ? 0.3 : 0) : 0]);
  };

  const orders = [...v.orders];
  const keys = [...(v.limiter ?? [])];
  const hash = new Hash();
  const hashes: string[] = [];
  const marks: [number, string][] = [];
  let phase = "";
  let towMove: "pit" | "grid" | null = null;
  let asked = v.askTow ?? Infinity;
  const feed = new PlayerDamageFeed();
  const damage = new CarDamage("off", PLAYER_HALF_LENGTH_M, PLAYER_HALF_WIDTH_M, () => {
    const c = dice();
    chances.push(c);
    return c;
  });
  const levels = [...(v.damage ?? [])];
  const hits = [...(v.hits ?? [])];
  let status: ReturnType<typeof damageStatusOf>;
  let wreckS = 0;
  let wrecked = false;
  let seen = "";
  for (let k = 0; k * DT < v.seconds; k++) {
    const now = k * DT;
    if (!v.given && now >= given.steer[given.steer.length - 1][0]) decide(now);
    while (levels.length && levels[0].at <= now) damage.level = levels.shift()!.level;
    while (hits.length && hits[0].at <= now) {
      const h = hits.shift()!;
      damage.registerImpact({ localX: h.x, localZ: h.z, speedMs: h.speed, source: h.wall ? "wall" : "car" });
    }
    while (orders.length && orders[0].at <= now) {
      const o = orders.shift()!;
      manager.setStrategy({ nextCompound: o.compound, repairDamage: o.repair, boxRequested: o.boxing });
    }
    while (keys.length && keys[0] <= now) {
      keys.shift();
      manager.toggleLimiter();
    }
    const inputs = { throttle: courseAt(given.throttle, now, at.throttle), brake: courseAt(given.brake, now, at.brake), analogSteer: courseAt(given.steer, now, at.steer), steerLeft: 0, steerRight: 0, clutch: 0, clutchBound: false, steerRim: false } as unknown as ControlInputs;
    const own = { throttle: inputs.throttle, brake: inputs.brake };
    // `resetRun`, then a flying lap
    if (wrecked) {
      wrecked = false;
      manager.reset(sim.tireCompound);
      immobile.reset();
      tow.cancel();
      towMove = null;
      feed.restart(sim.telemetry);
      sim.setDamageEffects(null);
      damage.reset();
      status = undefined;
      sim.speedLimiterMs = undefined;
      sim.resetToStartGrid(true);
      marks.push([now, "new run"]);
    }
    // `moveTowedCar`
    if (towMove === "pit" && lane && manager.box) {
      const b = manager.box;
      sim.restorePose({ x: b.x, z: b.z, yawRad: b.yawRad, speedMs: 0, s: lane.trackSAt(b.laneM), pitLane: true });
    } else if (towMove === "grid") {
      const slot = track.spawnGrid[track.spawnGrid.length - 1];
      sim.restorePose({ x: slot.position[0], z: slot.position[2], yawRad: slot.yawRad, speedMs: 0, s: slot.s });
    }
    towMove = null;
    // (the web runs the manager only where there is a lane)
    if (lane) {
      const real = Math.random;
      Math.random = () => {
        const c = dice();
        chances.push(c);
        return c;
      };
      const step = manager.update({ dtS: DT, lane: sim.telemetry.pitLane, trackS: sim.sMeters, speedMs: Math.abs(sim.vxMs), damage: status?.overall ?? 0, punctures: 0, canService: true });
      Math.random = real;
      if (step.serviced) {
        if (step.serviced.compound === sim.tireCompound) sim.fitNewTyres();
        else sim.tireCompound = step.serviced.compound;
        if (step.serviced.repair) {
          repairPlayerDamage(sim, feed, [damage]);
          marks.push([now, "repaired"]);
        }
      }
      const t = step.telemetry;
      if (t.phase !== phase) marks.push([now, (phase = t.phase)]);
      released ||= t.phase === "released";
      for (const y of [PHASES.indexOf(t.phase), Number(t.limiterOn), t.speedingCount, t.toBoxM ?? -1000, t.entryM ?? -1000, t.serviceLeftS, t.serviceTotalS, COMPOUNDS.indexOf(t.strategy.nextCompound), Number(t.strategy.boxRequested), t.stopsMade]) hash.add(y);
    }
    const limit = manager.limiterOn ? manager.limitKmh / 3.6 : undefined;
    manager.filterInputs(inputs, Math.abs(sim.vxMs), limit);
    sim.speedLimiterMs = limit;
    sim.step(DT, inputs);
    const tel = sim.telemetry;
    const found = immobile.update({
      dtS: DT, eligible: tel.pitLane == null && !manager.controlsLocked, speedKmh: Math.abs(tel.speedMs) * 3.6, ...own, clutch: 0, handbrake: 0,
      gear: tel.gear, engineStalled: tel.engineStalled === true, terminal: false, fuelEmpty: false, offTrack: tel.offTrack, limiterHolds: limit !== undefined && limit < 2,
    });
    const timeS = towPlan({ sM: sim.sMeters, boxS: 0, lapLengthM: L, repairS: repairS(status?.overall ?? 0, 0), countsForward: false }).timeS;
    const towStep = tow.update({ dtS: DT, offered: found?.actions === true, held: v.tow !== undefined && now >= v.tow[0] && now < v.tow[1] && !(own.brake > 0.5), asked: now >= asked, timeS });
    if (now >= asked) asked = Infinity;
    if (towStep.started) {
      marks.push([now, "tow"]);
      if (manager.box) towMove = "pit";
    }
    if (towStep.towing) manager.holdForTow(towStep.towing.leftS, towStep.towing.totalS);
    if (towStep.done) {
      marks.push([now, "towed"]);
      if (!manager.box) towMove = "grid";
      repairPlayerDamage(sim, feed, [damage]);
      manager.endTow();
    }
    for (const y of [found ? CAUSES.indexOf(found.cause) : -1, Number(found?.actions === true), towStep.hold, towStep.towing?.leftS ?? -1]) hash.add(y);
    for (const axis of ["x", "y", "z"] as const) hash.add(car.position[axis]);
    for (const w of car.wheels) for (const name of ["omega", "surfaceTempC", "pressurePsi", "coldPressurePsi"] as const) hash.add(w[name]);
    if (v.damage) {
      // As `soloDamageOn` has it
      if (damage.level !== "off") {
        const report = feed.update(damage, sim);
        if (report) marks.push([now, `broken: ${report.zone}${report.puncture ? ", a puncture" : ""}${report.terminal ? ", out" : ""}`]);
        wreckS = damage.terminal ? wreckS + DT : 0;
        if (wreckS >= 1.5) {
          wreckS = 0;
          wrecked = true;
        }
      } else {
        feed.skip(tel);
        if (!damage.pristine) {
          damage.reset();
          wreckS = 0;
          feed.apply(damage, sim);
        }
      }
      status = damageStatusOf(damage.level === "off" ? null : damage);
      const what = status ? (status.terminal ? "out" : "damaged") : "";
      if (what !== seen) marks.push([now, (seen = what) || "as new"]);
      for (const y of [status?.front, status?.rear, status?.left, status?.right, ...(status?.suspension ?? []), ...(status?.punctured ?? []).map(Number), status?.overall, status ? Number(status.terminal) : undefined, ["left", "right"].indexOf(status?.steerPull ?? "")]) hash.add(y ?? -1);
    }
    for (const y of [sim.sMeters, sim.vxMs, tel.currentLapTimeMs, Number(tel.lapInvalid), Number(tel.offTrack), COMPOUNDS.indexOf(sim.tireCompound)]) hash.add(y);
    if ((k + 1) % CHUNK === 0) hashes.push(hash.text);
  }
  console.error(`${v.name}: ${marks.map(([t, m]) => `${t.toFixed(3)} ${m}`).join(", ")}; at ${sim.sMeters.toFixed(1)} m, ${(sim.vxMs * 3.6).toFixed(0)} km/h, on ${sim.tireCompound}`);
  return { ...v, placed, chances, given, marks, hashes };
}

const VISITS: Visit[] = [
  { name: "a stop", seconds: 70, seed: 1, from: { beforeGuide: 60, speed: 19 }, orders: [{ at: 0.5, compound: "hard", repair: true, boxing: true }] },
  { name: "new tyres of the same kind, the limiter on before the line", seconds: 60, seed: 5, from: { beforeGuide: 20, speed: 19 }, limiter: [2, 3, 3.5], orders: [{ at: 0.1, compound: "soft", repair: false, boxing: true }] },
  { name: "past the box", seconds: 40, seed: 3, from: { beforeGuide: 30, speed: 19 }, misses: true, orders: [{ at: 0.1, compound: "medium", repair: true, boxing: true }] },
];
const still: Point[] = [[0, 0]];
/** Into the barrier beyond the pit road (`side` 1 for one on the right), and on the pads around it */
const broken = (side: number): Visit[] => [
  // Along it and into it, then towed off the grass
  {
    name: "scraped and towed", seconds: 48, seed: 11, from: { s: 60, lateral: side * 30, speed: 22 }, orders: [], damage: [{ at: 0, level: "full" }], askTow: 21,
    given: { steer: [[0, side * 0.25], [1.5, side * 0.25], [1.6, -side * 0.3], [2.5, side * 0.35], [5, side * 0.35], [5.1, 0]], throttle: [[0, 0.6], [5, 0.6], [5.1, 0], [42, 0], [42.5, 0.5]], brake: [[0, 0], [5, 0], [5.2, 1], [41.5, 1], [42, 0]] },
  },
  // And then a wheel torn off
  {
    name: "wrecked", seconds: 16, seed: 12, from: { s: 1690, lateral: side * 22, speed: 45 }, orders: [], damage: [{ at: 0, level: "full" }], hits: [{ at: 9, x: side * 0.8, z: -2, speed: 23, wall: true }],
    given: { steer: [[0, 0], [0.2, side * 0.9], [3, side * 0.9], [3.1, 0]], throttle: [[0, 1]], brake: still },
  },
  { name: "limping in for a repair", seconds: 80, seed: 13, from: { beforeGuide: 60, speed: 19 }, orders: [{ at: 0.5, compound: "soft", repair: true, boxing: true }], damage: [{ at: 0, level: "reduced" }], hits: [{ at: 1, x: 0.9, z: 2.4, speed: 9, wall: true }, { at: 2, x: -0.3, z: -2.6, speed: 12, wall: false }] },
  { name: "left as it is", seconds: 70, seed: 14, from: { beforeGuide: 60, speed: 19 }, orders: [{ at: 0.5, compound: "medium", repair: false, boxing: true }], damage: [{ at: 0, level: "full" }, { at: 66, level: "off" }], hits: [{ at: 0.3, x: 0.2, z: 2.6, speed: 9, wall: true }, { at: 1.4, x: 1, z: 0.3, speed: 11, wall: true }] },
  { name: "switched on after the hit", seconds: 9, seed: 15, from: { s: 60, lateral: side * 30, speed: 22 }, orders: [], damage: [{ at: 0, level: "off" }, { at: 4.5, level: "full" }],
    given: { steer: [[0, side * 0.25], [3, side * 0.25], [3.1, 0]], throttle: [[0, 0.6], [5, 0.6], [5.1, 1]], brake: still } },
];
const towed = (s: number, lateral: number): Visit[] => [
  { name: "a tow", seconds: 46, seed: 7, from: { s, lateral }, tow: [11, 13], stamps: [11.3, 11.6], orders: [{ at: 12.5, compound: "medium", repair: true, boxing: false }] },
  { name: "a tow by its button", seconds: 34, seed: 8, from: { s, lateral }, askTow: 10.5, orders: [] },
];

void (async () => {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  loader.register((parser) => {
    (parser as unknown as { loadTexture: () => Promise<THREE.Texture> }).loadTexture = () => Promise.resolve(new THREE.Texture());
    return { name: "no-pictures" } as never;
  });
  const callbacks = (loader as unknown as { pluginCallbacks: ((parser: unknown) => { name?: string })[] }).pluginCallbacks;
  (loader as unknown as { pluginCallbacks: unknown[] }).pluginCallbacks = callbacks.filter((cb) => {
    try {
      return !/texture/i.test(cb({ json: {}, options: {} } as never).name ?? "");
    } catch {
      return true;
    }
  });
  const read = async (file: string) => {
    const glb = readFileSync(file);
    const root = (await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "")).scene;
    root.name = "CircuitTrack";
    root.updateMatrixWorld(true);
    return root;
  };
  if (process.env.CIRCUIT) {
    const circuit = path.resolve(process.env.CIRCUIT);
    const file = path.resolve(process.env.MODEL ?? "");
    setActiveTrack("own", JSON.parse(readFileSync(circuit, "utf8")) as RawTrackJson);
    const root = await read(file);
    const at = Number(process.env.TOW_FROM ?? 500);
    const w = getActiveTrackData().getSampleAtDistance(at).width / 2;
    process.stdout.write(`${JSON.stringify({ chunk: CHUNK, circuits: [{ circuitFile: circuit, file, visits: [...VISITS, ...towed(at, w + 3)].map((v) => drive(v, root)) }] })}\n`);
    return;
  }
  const base = JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson;
  const made = (JSON.parse(readFileSync("native/tests/pit_road_reference.json", "utf8")) as { circuits: { file: string; pitLane: unknown; mesh: unknown }[] }).circuits;
  const circuits: unknown[] = [];
  for (const k of [10, 11]) {
    const raw = JSON.parse(JSON.stringify(base));
    raw.pitLane = made[k].pitLane;
    raw.metadata.mesh = made[k].mesh;
    setActiveTrack(`pit_${k}`, raw);
    const root = await read(made[k].file);
    circuits.push({ pits: k, visits: (k === 10 ? [...VISITS, ...towed(400, 14).slice(0, 1), ...broken(1)] : [VISITS[0], ...towed(400, 14).slice(1), ...broken(-1).slice(0, 2)]).map((v) => drive(v, root)) });
  }
  // Without a pit lane: the limiter, and a tow to the back of the grid
  setActiveTrack("test_pad", base);
  circuits.push({ visits: towed(400, 14).slice(0, 1).map((v) => drive({ ...v, limiter: [5] }, null)) });
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/pit-visit-reference.ts", chunk: CHUNK, circuits })}\n`);
})();
