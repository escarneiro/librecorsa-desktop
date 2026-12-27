/**
 * What the web's own effects of a driven car (`SimVisualFxManager`, sim/visual-fx.ts, with render/offtrack-debris.ts and
 * render/debris-pool.ts) make of made-up drives, for tests/car_particles_test.cpp: the puffs and the thrown chunks in
 * the air and the marks beside the road, frame by frame, with every chance drawn from a known row of numbers.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/car-particles-reference.ts > native/tests/car_particles_reference.json
 */
import * as THREE from "three";
import { DebrisPool } from "../../src/lib/render/debris-pool";
import { tyreSmokeLevel } from "../../src/lib/sim/tyre-slide-fx";
import { SimVisualFxManager } from "../../src/lib/sim/visual-fx";

function mulberry32(seed: number): () => number {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const random = mulberry32(20261228);
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const oneOf = <T,>(of: readonly T[]): T => of[Math.floor(random() * of.length)];
const round = (v: number) => Number(v.toPrecision(7));
const fine = (v: number) => Number(v.toPrecision(11));

const SURFACES = ["road", "kerb", "sausage", "runoff", "pitlane", "grass", "gravel"] as const;
type Kind = (typeof SURFACES)[number];
/** The physics' coarser name of each, as F12026CarSim gives it */
const typeOf = (kind: Kind) => (kind === "road" || kind === "pitlane" ? "asphalt" : kind === "sausage" ? "kerb" : kind === "gravel" ? "runoff" : kind);

interface Inside {
  particles: { age: number; maxAge: number }[];
  activeParticles: number;
  particleMesh: THREE.InstancedMesh;
  puffAttr: THREE.InstancedBufferAttribute;
  debrisPool: DebrisPool & { count: number; p: Float32Array; q: Float32Array; col: Float32Array };
  skidPositions: Float32Array;
  skidColors: Float32Array;
  skidHead: number;
}

/** All of a list of numbers in one, near enough alike for near numbers: their sum and the sum of their squares */
const sums = (values: number[]) => [values.length, round(values.reduce((a, v) => a + v, 0)), round(values.reduce((a, v) => a + v * v, 0))];

function drive(quality: "low" | "medium" | "high", frames: number, likes: readonly Kind[], calm: number) {
  const fx = new SimVisualFxManager();
  fx.setGraphicsQuality(quality);
  fx.pavedMarksOnMap = quality !== "low";
  // The spray off a wet road draws from the same chances, and isn't part of this
  fx.spray.emitCar = () => {};
  fx.spray.step = () => {};
  const inside = fx as unknown as Inside;
  const seed = Math.floor(random() * 4294967296);
  Math.random = mulberry32(seed);
  const at = new THREE.Vector3(between(-60, 60), between(-3, 3), between(-60, 60));
  let yaw = between(-3, 3);
  let speed = between(0, 60);
  let drift = 0;
  let surface: Kind = likes[0];
  let slip = 0.4;
  let slide = 0;
  let locked = 0;
  let spin = 1;
  let wet = 0;
  const frameRate = between(25, 240);
  const out = [];
  for (let f = 0; f < frames; f++) {
    const dt = chance(0.01) ? 0 : chance(0.02) ? between(0.05, 0.3) : between(0.7, 1.3) / frameRate;
    if (chance(0.03)) speed = chance(0.1) ? 0 : between(-6, 75);
    if (chance(0.05)) surface = oneOf(likes);
    if (chance(0.08)) {
      const grips = chance(calm);
      slip = grips ? between(0, 1.2) : between(1, 6);
      slide = grips ? between(0, 1) : between(0, 35);
      locked = grips || chance(0.5) ? 0 : random();
      spin = chance(0.6) ? 1 : between(0, 2.5);
      drift = grips ? 0 : between(-0.8, 0.8);
    }
    if (chance(0.02)) wet = chance(0.7) ? 0 : between(0, 0.4);
    if (chance(0.004)) at.x += 400;
    yaw += between(-0.6, 0.6) * dt;
    const q = new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-0.04, 0.04), yaw + drift, between(-0.04, 0.04), "YXZ"));
    at.x += Math.sin(yaw) * speed * dt;
    at.z += Math.cos(yaw) * speed * dt;
    const wheels = [[-0.8, 1.6], [0.8, 1.6], [-0.8, -1.4], [0.8, -1.4]].map(([wx, wz]) => {
      const p = new THREE.Vector3(wx, 0.33, wz).applyQuaternion(q).add(at);
      const kind = chance(0.03) ? oneOf(SURFACES) : surface;
      return {
        worldPos: p,
        zRoad: at.y + between(-0.02, 0.02),
        fzN: chance(0.03) ? between(0, 400) : between(1500, 7000),
        combinedSlipNorm: slip,
        slideSpeedMs: slide,
        lockShare: locked,
        surfaceType: typeOf(kind),
        surfaceKind: kind,
        spinVel: (speed / 0.33) * spin,
      };
    });
    const away = chance(0.01);
    fx.setWetness(wet);
    fx.update(dt, q, speed, wheels as never, [], !away);
    const n = inside.activeParticles;
    const m = inside.particleMesh.instanceMatrix.array;
    const c = inside.particleMesh.instanceColor!.array;
    const puffs: number[][] = [];
    for (let i = 0; i < n; i++)
      puffs.push([m[i * 16 + 12], m[i * 16 + 13], m[i * 16 + 14], m[i * 16], inside.puffAttr.getX(i), inside.puffAttr.getY(i), c[i * 3], c[i * 3 + 1], c[i * 3 + 2]].map(round));
    const pool = inside.debrisPool;
    const im = pool.mesh.instanceMatrix.array;
    const chunks: number[][] = [];
    for (let i = 0; i < pool.count; i++) {
      const size = [0, 4, 8].map((o) => Math.hypot(im[i * 16 + o], im[i * 16 + o + 1], im[i * 16 + o + 2]));
      chunks.push([...pool.p.slice(i * 3, i * 3 + 3), ...size, ...pool.q.slice(i * 4, i * 4 + 4), ...pool.col.slice(i * 3, i * 3 + 3)].map(round));
    }
    const left = new THREE.Vector3(1, 0, 0).applyQuaternion(q);
    const ahead = new THREE.Vector3(0, 0, 1).applyQuaternion(q);
    const whole = f % 40 === 39;
    out.push({
      dt: fine(dt),
      wet: fine(wet),
      car: away ? null : { speed: fine(speed), left: left.toArray().map(fine), ahead: ahead.toArray().map(fine), wheels: wheels.map((w) => [...w.worldPos.toArray(), w.zRoad, w.fzN, w.combinedSlipNorm, w.slideSpeedMs, w.lockShare, SURFACES.indexOf(w.surfaceKind), w.spinVel].map(fine)) },
      puffs: whole ? puffs : sums(puffs.flat().filter((_v, i) => i % 9 < 6)),
      chunks: whole ? chunks : sums(chunks.flat()),
      marks: inside.skidHead,
    });
  }
  const marks: number[][] = [];
  for (let i = 0; i < Math.min(900, inside.skidHead); i++) marks.push([...inside.skidPositions.slice(i * 12, i * 12 + 12), ...inside.skidColors.slice(i * 16, i * 16 + 4)].map(round));
  return { quality, seed, frames: out, marks };
}

const everywhere: readonly Kind[] = SURFACES;
const drives = [
  drive("high", 240, ["road", "road", "road", "kerb", "runoff"], 0.3),
  drive("high", 240, ["gravel", "gravel", "road"], 0.5),
  drive("high", 240, ["grass", "grass", "road"], 0.5),
  drive("high", 240, ["runoff", "kerb", "road"], 0.1),
  drive("medium", 240, everywhere, 0.3),
  drive("medium", 240, ["road"], 0),
  drive("low", 240, everywhere, 0.3),
  drive("low", 240, ["road", "gravel"], 0),
];

// More marks than are kept, on grass
const ring = drive("high", 1100, ["grass"], 0);

const slides = [];
for (let i = 0; i < 300; i++) {
  const s = [between(0, 9000), between(0, 3), between(0, 60), chance(0.5) ? 0 : random()] as const;
  slides.push([...s, tyreSmokeLevel(...s)]);
}

const amounts = (["low", "medium", "high"] as const).map((quality) => {
  const fx = new SimVisualFxManager();
  fx.setGraphicsQuality(quality);
  const own = fx as unknown as { particleBudget: number; debrisRate: number; debrisChunkRate: number; debrisChunkSize: number; debrisThicken: number; debrisPool: { budget: number } };
  return { quality, puffs: own.particleBudget, chunks: own.debrisPool.budget, rate: own.debrisRate, chunkRate: own.debrisChunkRate, chunkSize: own.debrisChunkSize, pieces: own.debrisThicken };
});

const rock = new DebrisPool().mesh.geometry;
process.stdout.write(
  `${JSON.stringify({
    madeBy: "native/tools/car-particles-reference.ts",
    surfaces: SURFACES,
    drives,
    ring: { seed: ring.seed, frames: ring.frames.map((f) => ({ dt: f.dt, wet: f.wet, car: f.car, marks: f.marks })), marks: ring.marks },
    slides,
    amounts,
    rock: { at: [...rock.getAttribute("position").array].map(round), normal: [...rock.getAttribute("normal").array].map(round) },
  })}\n`,
);
