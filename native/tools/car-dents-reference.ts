/**
 * How the web's `CarExtAnimations` (src/lib/render/car-ext-animations.ts) bends the bonnets and tails of made-up cars as
 * they break, for tests/car_dents_test.cpp: every node's place in chosen frames. Some of them open on a switch too. From
 * the root of a checkout of upstream's main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/car-dents-reference.ts > native/tests/car_dents_reference.json
 */
import * as THREE from "three";
import { CarExtAnimations } from "../../src/lib/render/car-ext-animations";
import type { CarExtFx, CarExtFxFrameContext } from "../../src/lib/render/car-ext-fx-types";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 40913;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const pick = <T,>(list: readonly T[]): T => list[Math.floor(random() * list.length)];
const round = (v: number, digits = 4) => Number(v.toFixed(digits));
const three = (lo: number, hi: number) => [round(within(lo, hi)), round(within(lo, hi)), round(within(lo, hi))];
const turn = () => new THREE.Quaternion(within(-1, 1), within(-1, 1), within(-1, 1), within(-1, 1)).normalize().toArray() as number[];

const cars = Array.from({ length: 60 }, () => {
  const nodes = Array.from({ length: 2 + Math.floor(random() * 4) }, (_, i) => ({
    name: pick(["Part", "HOOD", "Bonnet Left", "boot.main", "Boot_1"]) + i,
    position: three(-2, 2),
    turn: turn(),
    scale: chance(0.7) ? [1, 1, 1] : three(0.5, 2),
  }));
  const called = (name: string) => (chance(0.3) ? name.toUpperCase() : name);
  const physicsMeshFx = Array.from({ length: 1 + Math.floor(random() * 4) }, () => ({
    kind: pick(["deforming_hood", "deforming_hood", "deforming_rear", "deforming_rear", "mystery"]),
    nodes: chance(0.1) ? ["nowhere"] : [...nodes.filter(() => chance(0.5)), pick(nodes)].map((n) => called(n.name)),
    ...(chance(0.7) ? { axis: chance(0.15) ? [0, 0, 0] : chance(0.3) ? [0, 1, 0] : three(-1, 1) } : {}),
    amplitudeM: pick([0, 0.002, 0.006, 0.02]),
    frequencyHz: pick([0, 8, 14, 23.5]),
  }));
  const animations = nodes
    .filter(() => chance(0.3))
    .map((n, i) => ({ id: `a${i}`, kind: "hood", source: "extra_b", durationS: 0.5, procedural: { node: n.name, axis: three(-1, 1), angleDeg: Math.round(within(-70, 70)), translate: three(-0.2, 0.2) } }));
  const extFx = { version: 1, animations, physicsMeshFx };

  const root = new THREE.Group();
  const car = new THREE.Group();
  car.name = "CAR";
  root.add(car);
  const objects = nodes.map((n) => {
    const o = new THREE.Object3D();
    o.name = THREE.PropertyBinding.sanitizeNodeName(n.name);
    o.userData.rawName = n.name;
    o.position.fromArray(n.position);
    o.quaternion.fromArray(n.turn);
    o.scale.fromArray(n.scale);
    car.add(o);
    return o;
  });
  const fx = new CarExtAnimations(root, [], extFx as unknown as CarExtFx);
  const switches = fx.getExtraSwitches();
  const t = { throttle: 0, brake: 0, steer: 0, rpm: 900, speedKmh: 0, gear: 1, runId: 1 } as unknown as CarTelemetry;
  const ctx = { nowS: 0, extraSwitches: switches, rainIntensity: 0, wiperPhase: 0 } as unknown as CarExtFxFrameContext;
  let damage: { front: number; rear: number } | undefined;
  const frames = Array.from({ length: 80 }, (_, f) => {
    if (chance(0.12)) damage = chance(0.25) ? undefined : { front: chance(0.2) ? 0 : round(within(0, 1.1)), rear: chance(0.2) ? 0 : round(within(0, 1.1)) };
    // A little less than before: mended slowly, not at once
    else if (damage && chance(0.05)) damage = { front: damage.front * 0.95, rear: damage.rear * 0.95 };
    if (chance(0.1)) t.speedKmh = chance(0.2) ? 8 : round(within(0, 260), 1);
    if (chance(0.05)) switches.b = !switches.b;
    (t as unknown as Record<string, unknown>).practiceDamage = damage;
    ctx.dtS = pick([0.004, 0.016, 0.033, 0.05, 0.3]);
    fx.update(t, ctx);
    return {
      car: [damage?.front ?? 0, damage?.rear ?? 0, t.speedKmh, switches.b ? 1 : 0, ctx.dtS],
      places: f % 4 === 3 ? objects.map((o) => (o.updateMatrix(), o.matrix.toArray())) : null,
    };
  });
  return { nodes, extFx, frames };
});
console.log(JSON.stringify({ cars }));
