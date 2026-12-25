/**
 * What the web's `CarExtAnimations` (src/lib/render/car-ext-animations.ts) makes of made-up cars whose doors, bonnets,
 * wings and other parts move, for tests/car_extras_test.cpp: every moved node's place after chosen frames, and which
 * extra switches the car has and which open a part of its body. No two animations move the same node: what the port
 * does then is its own. From the root of a checkout of upstream's main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/car-extras-reference.ts > native/tests/car_extras_reference.json
 */
import * as THREE from "three";
import { CarExtAnimations } from "../../src/lib/render/car-ext-animations";
import { extraSlotsInUse } from "../../src/lib/render/car-ext-fx";
import type { CarExtFx, CarExtFxFrameContext } from "../../src/lib/render/car-ext-fx-types";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 82531;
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
const single = (list: number[]) => Array.from(new Float32Array(list));
const turn = () => new THREE.Quaternion(within(-1, 1), within(-1, 1), within(-1, 1), within(-1, 1)).normalize().toArray() as number[];
const SLOTS = ["a", "b", "c", "d", "e", "f", "g", "h"] as const;
const SOURCES = ["extra_a", "extra_b", "extra_c", "extra_h", "open_door", "speed", "speed", "brake", "brake", "throttle", "rpm", "drs", "rain_light", "headlights", "reverse", "always", "steer", "water_temp", "mystery"];

const cars = Array.from({ length: 80 }, () => {
  const count = 2 + Math.floor(random() * 6);
  const nodes = Array.from({ length: count }, (_, i) => ({
    name: pick(["Part", "Door Left", "HOOD", "wing.main", "Boot_1"]) + i,
    position: three(-2, 2),
    turn: turn(),
    scale: chance(0.7) ? [1, 1, 1] : three(0.5, 2),
  }));
  const clips: { name: string; channels: { node: number; path: "position" | "quaternion" | "scale"; times: number[]; values: number[] }[] }[] = [];
  const animations: Record<string, unknown>[] = [];
  nodes.forEach((n, i) => {
    if (chance(0.15)) return;
    const kind = pick(["door", "hood", "boot", "extra", "wing", "wing", "wing"]);
    const entry: Record<string, unknown> = { id: `part${i}`, kind, source: kind === "wing" && chance(0.3) ? "brake" : pick(SOURCES), durationS: pick([0, 0.2, 0.5, 1, 1.4]) };
    if (chance(0.15)) entry.invert = true;
    if (chance(0.15)) entry.loop = true;
    if (chance(0.5)) entry.minInput = entry.source === "brake" ? pick([0.1, 0.4, 60, 100]) : entry.source === "speed" ? pick([0, 40, 90]) : round(within(0, 1));
    if (chance(0.5)) entry.maxInput = entry.source === "brake" ? pick([0.6, 1, 180, 90, 60, 0.1]) : entry.source === "speed" ? pick([50, 90, 115, 200]) : round(within(0.5, 2));
    if (chance(0.6)) {
      const name = `Ext_Clip_${i}`;
      const keys = 1 + Math.floor(random() * 6);
      const times = single(Array.from({ length: keys }, (_, k) => k * 0.25));
      const channels = (["position", "quaternion", "scale"] as const)
        .filter((p) => (p === "quaternion" ? true : chance(0.4)))
        .map((path) => ({ node: i, path, times, values: single(times.flatMap(() => (path === "quaternion" ? turn() : three(0.5, 1.5)))) }));
      clips.push({ name, channels });
      entry.clipName = chance(0.3) ? name.toLowerCase() : name;
    } else {
      entry.procedural = { node: chance(0.3) ? n.name.toUpperCase() : n.name, axis: chance(0.1) ? [0, 0, 0] : three(-1, 1), angleDeg: Math.round(within(-90, 90)), ...(chance(0.4) ? { translate: three(-0.3, 0.3) } : {}) };
    }
    if (chance(0.05)) delete entry.durationS;
    animations.push(entry);
  });
  // One that names nothing here
  if (chance(0.3)) animations.push({ id: "gone", kind: "door", source: "extra_g", durationS: 1, procedural: { node: "nowhere", axis: [1, 0, 0], angleDeg: 40 } });
  const extFx: Record<string, unknown> = { version: 1, animations };
  if (chance(0.6)) extFx.extraSwitches = SLOTS.filter(() => chance(0.3)).map((slot) => ({ slot, name: slot, defaultOn: chance(0.4) }));
  if (chance(0.4)) extFx.emissives = [{ id: "lamp", source: pick(["extra_d", "extra_f", "brake"]), nodes: [], materials: [], color: [1, 1, 1] }];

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
  const made = clips.map(
    (c) =>
      new THREE.AnimationClip(
        c.name,
        -1,
        c.channels.map((ch) => {
          const track = `${objects[ch.node].name}.${ch.path}`;
          return ch.path === "quaternion" ? new THREE.QuaternionKeyframeTrack(track, ch.times, ch.values) : new THREE.VectorKeyframeTrack(track, ch.times, ch.values);
        }),
      ),
  );
  const fx = new CarExtAnimations(root, made, extFx as unknown as CarExtFx);
  const switches = fx.getExtraSwitches();
  const start = SLOTS.map((s) => switches[s]);

  const t = { throttle: 0, brake: 0, steer: 0, rpm: 900, speedKmh: 0, gear: 1, runId: 1 } as unknown as CarTelemetry & Record<string, number>;
  const ctx = { dtS: 0, nowS: 0, headlightsOn: false, highBeamOn: false, sunElevationDeg: 40, rainIntensity: 0, wiperPhase: 0, wiperActive: false, turnLeft: false, turnRight: false, hazard: false, extraSwitches: switches } as unknown as CarExtFxFrameContext;
  const frames = Array.from({ length: 60 }, (_, f) => {
    if (chance(0.15)) {
      t.speedKmh = round(within(0, 260), 1);
      t.throttle = chance(0.2) ? 0.03 : round(within(0, 1));
      t.brake = chance(0.4) ? 0 : chance(0.2) ? 0.15 : round(within(0, 1));
      (t as Record<string, number>).steer = 0;
      t.rpm = Math.round(within(0, 9000));
      t.gear = pick([-1, 0, 1, 3]);
    }
    if (chance(0.1)) ctx.headlightsOn = !ctx.headlightsOn;
    if (chance(0.1)) ctx.rainIntensity = pick([0, 0.1, 0.5]);
    const slot = pick(SLOTS);
    if (chance(0.2)) switches[slot] = !switches[slot];
    ctx.dtS = pick([0.004, 0.016, 0.033, 0.05, 0.3, 0]);
    fx.update(t, ctx);
    return {
      car: [t.throttle, t.brake, t.gear, t.rpm, t.speedKmh],
      around: [ctx.headlightsOn, ctx.rainIntensity, SLOTS.map((s) => switches[s])],
      seconds: ctx.dtS,
      places: f % 4 === 3 ? objects.map((o) => (o.updateMatrix(), o.matrix.toArray())) : null,
    };
  });
  return { nodes, clips, extFx, there: SLOTS.map((s) => extraSlotsInUse(extFx as unknown as CarExtFx).includes(s)), opens: SLOTS.map((s) => fx.panelSlots.includes(s)), start, frames };
});
console.log(JSON.stringify({ cars }));
