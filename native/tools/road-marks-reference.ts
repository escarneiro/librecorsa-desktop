/**
 * What the web's TrackStateMap draws into its picture of the road, for tests/road_marks_test.cpp: the squares it keeps of
 * made-up circuits, and what made-up drives over them lay, frame by frame (rubber, marks, dirt, marbles, fading), with a
 * renderer that only writes down what it is given; the last drives go through rain that comes and goes. And the marks' darkness for made-up slides (tyre-slide-fx.ts).
 *
 * From the repository's root:
 *   npx tsx native/tools/road-marks-reference.ts > native/tests/road_marks_reference.json
 */
import * as THREE from "three";
import type { BuiltTrackData } from "../../src/lib/track-data";
import { setAsphaltWetness } from "../../src/lib/render/asphalt-sheen";
import { buildTrackStateLayout, TrackStateMap } from "../../src/lib/render/track-state-map";
import { lockShareOf, tyreMarkLevel, tyreSlideHeatKw } from "../../src/lib/sim/tyre-slide-fx";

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
const random = mulberry32(20261227);
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;

/** Of a list of numbers: how many, and their bits hashed as tools/fingerprint.ts does */
const view = new DataView(new ArrayBuffer(8));
function hash(values: ArrayLike<number>): string {
  let a = 0x811c9dc5;
  let b = 0x1234567;
  for (let i = 0; i < values.length; i++) {
    view.setFloat64(0, values[i]);
    for (const word of [view.getUint32(0), view.getUint32(4)]) {
      a = Math.imul(a ^ word, 0x01000193);
      a ^= a >>> 15;
      b = Math.imul(b ^ word, 0x5bd1e995);
      b ^= b >>> 13;
    }
  }
  return `${(a >>> 0).toString(16).padStart(8, "0")}${(b >>> 0).toString(16).padStart(8, "0")}`;
}

interface Sample {
  position: { x: number; z: number };
  binormal: { x: number; z: number };
  width: number;
}

/** A wavy ring, or a road with two ends */
function makeRoad(length: number, open: boolean): Sample[] {
  const samples: Sample[] = [];
  const n = Math.max(3, Math.round(length / between(2, 12)));
  const cx = between(-900, 900);
  const cz = between(-900, 900);
  const wave = between(0, 0.35);
  const waves = 2 + Math.floor(random() * 5);
  const width = between(7, 24);
  const at = (i: number) => {
    const t = i / n;
    if (open) return { x: cx + length * (t - 0.5), z: cz + 40 * wave * Math.sin(t * waves * 6) };
    const r = (length / (2 * Math.PI)) * (1 + wave * Math.sin(waves * t * 2 * Math.PI));
    return { x: cx + r * Math.cos(t * 2 * Math.PI), z: cz + r * Math.sin(t * 2 * Math.PI) };
  };
  for (let i = 0; i < n; i++) {
    const p = at(i);
    const q = at(i + 0.01);
    const dx = q.x - p.x;
    const dz = q.z - p.z;
    const l = Math.hypot(dx, dz);
    samples.push({ position: p, binormal: { x: -dz / l, z: dx / l }, width: width + Math.sin(i / 9) });
  }
  return samples;
}
const roadOut = (s: Sample[]) => s.map((p) => [p.position.x, p.position.z, p.binormal.x, p.binormal.z, p.width]);
const trackOf = (samples: Sample[]) => ({ samples }) as unknown as BuiltTrackData;

const layouts = [];
for (const [length, open, texels, most] of [
  [400, false, 64, 2048], [900, true, 64, 2048], [2200, false, 64, 2048], [5200, false, 64, 2048], [6100, false, 64, 1024], [1500, true, 32, 512], [9000, false, 64, 1024], [30, false, 64, 2048],
] as const) {
  const samples = makeRoad(length, open);
  const l = buildTrackStateLayout(trackOf(samples), texels, most);
  layouts.push({
    road: roadOut(samples), texels, most,
    layout: l && { tileM: l.tileM, minX: l.minX, minZ: l.minZ, gridW: l.gridW, gridH: l.gridH, slotsPerRow: l.slotsPerRow, atlasW: l.atlasW, atlasH: l.atlasH, slots: l.slots, slotOf: hash(l.slotOf), index: hash(l.index) },
  });
}

/** What a frame gave the renderer */
interface Drawn {
  clear: boolean;
  fade: number[];
  vertices: number;
  hash: string;
  first: number[];
}

const SURFACES = ["road", "road", "road", "road", "road", "kerb", "sausage", "runoff", "gravel", "grass", "pitlane"];

function drive(frames: number, rainy = false) {
  const samples = makeRoad(between(300, 1200), false);
  const map = new TrackStateMap(trackOf(samples));
  map.setQuality("high");
  let clear = false;
  let drawn: Drawn | null = null;
  const renderer = {
    xr: { enabled: false },
    autoClear: true,
    getRenderTarget: () => null,
    setRenderTarget: () => {},
    getClearColor: () => {},
    getClearAlpha: () => 1,
    setClearColor: () => {},
    clear: () => {
      clear = true;
    },
    render: (scene: THREE.Scene) => {
      const [fade, stamp] = scene.children as THREE.Mesh[];
      const m = fade.material as THREE.MeshBasicMaterial;
      const count = stamp.visible ? stamp.geometry.drawRange.count : 0;
      const values: number[] = [];
      const p = stamp.geometry.getAttribute("position").array;
      const c = stamp.geometry.getAttribute("color").array;
      for (let v = 0; v < count; v++) values.push(p[v * 3], p[v * 3 + 1], c[v * 4], c[v * 4 + 1], c[v * 4 + 2], c[v * 4 + 3]);
      drawn = { clear, fade: fade.visible ? [m.color.r, m.color.g, m.color.b, m.opacity] : [0, 0, 0, 0], vertices: count, hash: hash(values), first: values.slice(0, 6) };
    },
  } as unknown as THREE.WebGLRenderer;

  const seed = Math.floor(random() * 4294967296);
  Math.random = mulberry32(seed);
  // Along the road, in and out of it, sliding now and then
  let s = random() * samples.length;
  let speed = between(5, 80);
  let lateral = 0;
  let surface = "road";
  let mark = 0;
  let brake = 0;
  const frameRate = between(25, 240);
  const out = [];
  let wetness = 0;
  let rain = 0;
  setAsphaltWetness(0, 0, 0);
  for (let f = 0; f < frames; f++) {
    if (rainy) {
      if (chance(0.06)) wetness = chance(0.4) ? between(0, 0.1) : random();
      if (chance(0.06)) rain = chance(0.4) ? 0 : random();
      setAsphaltWetness(wetness, wetness * 0.5, rain);
    }
    const dt = chance(0.02) ? between(0.05, 0.4) : between(0.7, 1.3) / frameRate;
    if (chance(0.05)) speed = chance(0.1) ? 0 : between(1, 90);
    if (chance(0.08)) surface = SURFACES[Math.floor(random() * SURFACES.length)];
    if (chance(0.1)) mark = chance(0.5) ? 0 : random();
    if (chance(0.1)) brake = chance(0.5) ? 0 : random();
    lateral = THREE.MathUtils.clamp(lateral + between(-1, 1) * speed * dt * 0.3, -14, 14);
    s += (speed * dt) / 4;
    if (chance(0.01)) s = random() * samples.length;
    const i = ((Math.floor(s) % samples.length) + samples.length) % samples.length;
    const a = samples[i];
    const b = samples[(i + 1) % samples.length];
    const t = s - Math.floor(s);
    const x = a.position.x + (b.position.x - a.position.x) * t + a.binormal.x * lateral;
    const z = a.position.z + (b.position.z - a.position.z) * t + a.binormal.z * lateral;
    const yaw = Math.atan2(b.position.x - a.position.x, b.position.z - a.position.z) + between(-0.02, 0.02);
    const q = new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-0.05, 0.05), yaw, between(-0.05, 0.05)));
    const turning = chance(0.3) ? 0 : between(-1.2, 1.2);
    const wheels = [[-0.8, 1.6], [0.8, 1.6], [-0.8, -1.4], [0.8, -1.4]].map(([wx, wz]) => {
      const p = new THREE.Vector3(wx, 0, wz).applyQuaternion(q);
      const under = chance(0.05) ? "grass" : surface;
      return {
        worldPos: { x: x + p.x, z: z + p.z },
        fzN: chance(0.03) ? between(0, 400) : between(1500, 7000),
        combinedSlipNorm: mark > 0 ? 1 + 2 * mark : 0.5,
        slideSpeedMs: 30 * mark,
        lockShare: chance(0.1) ? random() : 0,
        surfaceType: under,
        surfaceKind: under,
      };
    });
    // Paused, or in the menus
    const away = chance(0.02);
    map.update(dt, away ? null : ({ wheels, worldQuaternion: q, yawRateRadS: turning, vxMs: chance(0.1) ? -speed : speed, telemetry: { brake } } as never), [], false);
    drawn = null;
    clear = false;
    map.render(renderer, dt);
    const left = new THREE.Vector3(1, 0, 0).applyQuaternion(q);
    out.push({
      dt,
      ...(rainy ? { wetness, rain } : {}),
      car: away ? null : { speed, turning, brake, left: [left.x, left.z], wheels: wheels.map((w) => [w.worldPos.x, w.worldPos.z, w.fzN, w.combinedSlipNorm, w.slideSpeedMs, w.lockShare, SURFACES.indexOf(w.surfaceKind)]) },
      drawn: drawn as Drawn | null,
    });
  }
  return { road: roadOut(samples), seed, frames: out };
}

const drives = [];
for (let d = 0; d < 12; d++) drives.push(drive(160));
for (let d = 0; d < 8; d++) drives.push(drive(200, true));

const slides = [];
for (let i = 0; i < 400; i++) {
  const load = chance(0.1) ? between(0, 320) : between(300, 9000);
  const slip = between(0, 3);
  const speed = chance(0.05) ? 0 : between(0, 60);
  const tread = between(-60, 30);
  const road = between(-10, 80);
  const locked = lockShareOf(tread, road);
  slides.push([load, slip, speed, tread, road, locked, tyreSlideHeatKw(load, slip, speed, locked), tyreMarkLevel(load, slip, speed, locked)]);
}

process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/road-marks-reference.ts", surfaces: SURFACES, layouts, drives, slides })}\n`);
