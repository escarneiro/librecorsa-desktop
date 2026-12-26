/**
 * What the web's `CarExtParticles` (src/lib/render/car-ext-particles.ts) makes of made-up exhausts and brakes on made-up
 * drives, for tests/car_fumes_test.cpp: every flame, puff and spark of chosen frames.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/car-fumes-reference.ts > native/tests/car_fumes_reference.json
 */
import * as THREE from "three";
import type { CarExtFx, CarExtFxFrameContext } from "../../src/lib/render/car-ext-fx-types";
import { CarExtParticles } from "../../src/lib/render/car-ext-particles";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 71224;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const round = (v: number, digits = 4) => Number(v.toFixed(digits));
const three = (lo: number, hi: number) => [round(within(lo, hi)), round(within(lo, hi)), round(within(lo, hi))];

type Json = Record<string, unknown>;
const maybe = (p: number, key: string, value: () => unknown): Json => (chance(p) ? { [key]: value() } : {});

function madeUpEffects(variant: number): Json {
  const color = () => (chance(0.12) ? [0, 0, 0] : three(-0.2, chance(0.3) ? 4 : 1));
  const direction = () => (chance(0.1) ? [0, 0, 0] : chance(0.1) ? [0, -1, 0] : three(-1, 1));
  const flames = Array.from({ length: variant % 3 === 2 ? 0 : 1 + Math.floor(random() * 3) }, () => ({
    position: three(-2, 2),
    ...maybe(0.9, "direction", direction),
    ...maybe(0.9, "sizeM", () => round(within(0.01, 0.4))),
    ...maybe(0.85, "color", color),
    ...maybe(0.4, "minRpm", () => Math.round(within(800, 6000))),
  }));
  const kinds = ["exhaust_smoke", "exhaust_smoke", "brake_dust", "brake_dust", "brake_sparks", "confetti"];
  const particles = Array.from({ length: variant % 3 === 0 ? 0 : 1 + Math.floor(random() * 5) }, () => {
    // Only some cars have their sparks apart
    const kind = kinds[Math.floor(random() * (variant % 2 === 0 ? 4 : 6))];
    return {
      kind,
      position: three(-2, 2),
      ...maybe(0.9, "direction", direction),
      ...maybe(0.7, "color", color),
      ...maybe(0.8, "intensity", () => round(within(0, 2.5))),
      ...maybe(0.5, "sizeM", () => round(within(0.01, 0.4))),
      ...maybe(0.6, "corner", () => Math.floor(random() * 4)),
    };
  });
  return { version: 1, ...(flames.length ? { exhaustFlames: flames } : {}), ...(particles.length ? { particles } : {}) };
}

const matrix = new THREE.Matrix4();
const turn = new THREE.Quaternion();
const colour = new THREE.Color();

/** Everything seen: 16 of its place, 3 of its colour, 1 of its alpha */
function seen(fx: CarExtParticles) {
  const flames: number[][] = [];
  const cores: number[][] = [];
  const pools: Record<string, number[][]> = { EXT_PARTICLE_SMOKE_POOL: [], EXT_PARTICLE_SPARK_POOL: [] };
  for (const child of fx.root.children) {
    if (child instanceof THREE.InstancedMesh) {
      for (let i = 0; child.visible && i < child.count; i++) {
        child.getMatrixAt(i, matrix);
        child.getColorAt(i, colour);
        pools[child.name].push([...matrix.elements, ...colour.toArray(), (child.material as THREE.MeshBasicMaterial).opacity]);
      }
      continue;
    }
    if (!child.visible) continue;
    child.children.forEach((o, i) => {
      if (!o.visible) return;
      const mesh = o as THREE.Mesh<THREE.BufferGeometry, THREE.MeshBasicMaterial>;
      turn.multiplyQuaternions(child.quaternion, mesh.quaternion);
      matrix.compose(child.position, turn, mesh.scale);
      (i === 0 ? flames : cores).push([...matrix.elements, ...mesh.material.color.toArray(), mesh.material.opacity]);
    });
  }
  const tidy = (rows: number[][]) => rows.map((row) => row.map((v) => Number(v.toPrecision(9))));
  return [tidy(flames), tidy(cores), tidy(pools.EXT_PARTICLE_SMOKE_POOL), tidy(pools.EXT_PARTICLE_SPARK_POOL)];
}

/** The last few are cars whose engine smokes once a hit has broken it */
const DRIVES = 24;
const BROKEN = 8;
const engines = () => ({
  version: 1,
  particles: Array.from({ length: 1 + Math.floor(random() * 2) }, () => ({
    kind: "engine_smoke",
    position: three(-2, 2),
    ...maybe(0.8, "direction", () => three(-1, 1)),
    ...maybe(0.5, "color", () => three(0, 1)),
    ...maybe(0.7, "intensity", () => round(within(0, 2.5))),
    ...maybe(0.6, "sizeM", () => round(within(0.01, 0.4))),
  })),
});

const drives = Array.from({ length: DRIVES + BROKEN }, (_, variant) => {
  const breaks = variant >= DRIVES;
  const effects = breaks ? engines() : madeUpEffects(variant);
  let damage: { front: number; rear: number; overall: number } | undefined;
  const fx = new CarExtParticles(new THREE.Group(), effects as unknown as CarExtFx);
  const car = { throttle: 1, brake: 0, gear: 2, rpm: 7000, speedKmh: 90, brakeTemps: [300, 300, 300, 300], stalled: false };
  let nowS = 0;
  const frames = Array.from({ length: 420 }, (_, i) => {
    if (chance(0.03)) car.throttle = chance(0.5) ? 0 : round(within(-0.1, 1.1));
    if (chance(0.03)) car.throttle = 1;
    if (chance(0.03)) car.brake = chance(0.5) ? 0 : round(within(0, 1.1));
    if (chance(0.02)) car.gear = Math.floor(within(-1, 7));
    if (chance(0.02)) car.rpm = Math.round(within(0, 9500));
    else car.rpm = Math.max(0, Math.round(car.rpm + within(-130, 130)));
    if (chance(0.02)) car.speedKmh = chance(0.3) ? round(within(0, 40)) : round(within(0, 320));
    if (chance(0.03)) car.brakeTemps = car.brakeTemps.map(() => Math.round(within(150, 950)));
    if (chance(0.01)) car.stalled = !car.stalled;
    if (breaks && chance(0.03)) damage = chance(0.25) ? undefined : { front: round(within(0, 1)), rear: round(within(0, 1)), overall: round(within(0, 1)) };
    const dtS = chance(0.02) ? round(within(0.05, 0.24)) : 1 / 60;
    nowS += dtS;
    fx.update(
      { ...car, engineStalled: car.stalled, brakeTempsC: car.brakeTemps, runId: 1, practiceDamage: damage } as unknown as CarTelemetry,
      { dtS, nowS } as CarExtFxFrameContext
    );
    const all = seen(fx);
    return {
      car: [car.throttle, car.brake, car.gear, car.rpm, car.speedKmh, car.stalled ? 1 : 0, ...car.brakeTemps, dtS, ...(breaks ? [damage?.front ?? 0, damage?.rear ?? 0, damage?.overall ?? 0] : [])],
      counts: all.map((some) => some.length),
      ...(i % 7 === 0 ? { all } : {}),
    };
  });
  return { effects, frames };
});

console.log(JSON.stringify({ drives }));
