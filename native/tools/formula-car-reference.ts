/**
 * What the web version's own code makes of a single-seater, for `tests/formula_car_test.cpp` to compare the native one
 * with: how its suspension's arms stand (src/lib/render/suspension-arms.ts, on Three.js), and its steering wheel's page
 * with the flaps' sign and a setting just changed (steering-display.ts).
 *
 *   npx tsx native/tools/formula-car-reference.ts > native/tests/formula_car_reference.json
 *
 * The cars and drives are made up, by chance from a fixed seed.
 */
import * as THREE from "three";
import { SteeringWheelDisplay } from "../../src/lib/render/steering-display";
import { createSuspensionArms, type ArmHub } from "../../src/lib/render/suspension-arms";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 20270101;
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
type Json = Record<string, unknown>;

/** A canvas that notes what is painted on it, as [left, top, width, height, colour] and [x, y, words, font, align, baseline, narrow, widest, colour] */
class Canvas {
  width = 300;
  height = 150;
  page: unknown[] = [];
  private readonly ctx = new Context(this);
  getContext() { return this.ctx; }
}
class Context {
  fillStyle = "#000000";
  font = "10px sans-serif";
  textAlign = "start";
  textBaseline = "alphabetic";
  private at = { x: 0, y: 0, across: 1 };
  private kept: { x: number; y: number; across: number }[] = [];
  constructor(readonly canvas: Canvas) {}
  private colour() {
    const c = this.fillStyle;
    const hex = /^#(..)(..)(..)$/.exec(c);
    if (hex) return hex.slice(1).map((v) => parseInt(v, 16));
    return /^rgb\((\d+), ?(\d+), ?(\d+)\)$/.exec(c)!.slice(1).map(Number);
  }
  clearRect() { this.canvas.page = []; }
  fillRect(x: number, y: number, w: number, h: number) {
    if (x === 0 && y === 0 && w === this.canvas.width && h === this.canvas.height) this.canvas.page = [];
    this.canvas.page.push([x, y, w, h, this.colour()]);
  }
  fillText(words: string, x: number, y: number, widest = 0) {
    this.canvas.page.push([
      this.at.x + x * this.at.across, this.at.y + y, words, this.font, this.textAlign === "start" ? "left" : this.textAlign,
      this.textBaseline, this.at.across, widest, this.colour(),
    ]);
  }
  save() { this.kept.push({ ...this.at }); }
  restore() { this.at = this.kept.pop()!; }
  translate(x: number, y: number) { this.at.x += x * this.at.across; this.at.y += y; }
  scale(x: number) { this.at.across *= x; }
}
(globalThis as Json).document = { createElement: () => new Canvas() };

const SIDES = ["LF", "RF", "LR", "RR"];
const KINDS = ["link", "wishbone", "trackrod"] as const;

function armsOf(): Json {
  const root = new THREE.Group();
  const lean = new THREE.Group();
  const body = new THREE.Group();
  root.add(lean);
  lean.add(body);
  const centres = SIDES.map((_, i) => new THREE.Vector3((i % 2 ? -1 : 1) * 0.8, 0.36, i < 2 ? 1.7 : -1.7));
  const hubs = new Map<string, ArmHub>();
  const pivots = centres.map((centre, i) => {
    const steer = new THREE.Group();
    steer.position.copy(centre);
    root.add(steer);
    hubs.set(SIDES[i], { steer, centre });
    return steer;
  });
  const arms: Json[] = [];
  const objects = SIDES.flatMap((side, i) => KINDS.map((kind, k) => {
    const o = new THREE.Object3D();
    o.name = `ARM_${side}_${k}`;
    const inwards = i % 2 ? -1 : 1;
    o.position.set(inwards * round(within(0.15, 0.3)), round(within(0.2, 0.5)), centres[i].z + round(within(-0.3, 0.3)));
    const tip = [inwards * round(within(0.65, 0.75)), round(within(0.2, 0.5)), centres[i].z + round(within(-0.1, 0.1))];
    o.quaternion.set(within(-0.3, 0.3), within(-0.3, 0.3), within(-0.3, 0.3), 1).normalize();
    o.userData = { arm: { kind, tip } };
    o.updateMatrix();
    arms.push({ name: o.name, local: o.matrix.toArray(), kind, tip });
    body.add(o);
    return o;
  }));
  const moving = createSuspensionArms(body, root, hubs, new THREE.Matrix4())!;
  const frames = Array.from({ length: 6 }, () => {
    const places = pivots.map((p, i) => {
      p.position.set(centres[i].x, centres[i].y + round(within(-0.06, 0.06)), centres[i].z);
      p.rotation.y = i < 2 ? round(within(-0.35, 0.35)) : 0;
      return [...p.position.toArray(), p.rotation.y];
    });
    lean.position.set(0, round(within(-0.03, 0.03)), 0);
    lean.quaternion.setFromEuler(new THREE.Euler(within(-0.03, 0.03), 0, within(-0.03, 0.03)));
    lean.updateMatrix();
    moving.update();
    return { hubs: places, body: lean.matrix.toArray(), arms: objects.map((o) => { o.updateMatrix(); return o.matrix.toArray(); }) };
  });
  return { centres: centres.map((c) => c.toArray()), arms, frames };
}

const DIALS = ["brakeBiasPct", "brakeMigrationPct", "diffEntry", "diffMid", "diffExit", "engineMap", "tcLevel", "tc2Level", "tcSlipAngleLevel", "absLevel", "motorDeployKw", "regenKw"];

function wheelOf(onStraights: boolean): Json {
  const steer = new THREE.Group();
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute("position", new THREE.Float32BufferAttribute([0, 0, 0, 0.1, 0, 0, 0.1, 0.06, 0, 0, 0.06, 0], 3));
  geometry.setIndex([0, 1, 2, 0, 2, 3]);
  const material = new THREE.MeshStandardMaterial();
  material.name = "INT_DISPLAY";
  const mesh = new THREE.Mesh(geometry, material);
  steer.add(mesh);
  const display = new SteeringWheelDisplay(steer, [8800, 12400]);
  const canvas = (mesh.material as THREE.MeshStandardMaterial).emissiveMap!.image as unknown as Canvas;
  const tuner: Record<string, number | string> = {
    brakeBiasPct: 56, brakeMigrationPct: 2, diffEntry: 40, diffMid: 45, diffExit: 50, engineMap: 1, tcLevel: 3, tc2Level: 3, tcSlipAngleLevel: 3,
    absLevel: 3, motorDeployKw: 120, regenKw: 100, ersMode: "RAC",
  };
  let nowMs = 0;
  const frames = Array.from({ length: 60 }, () => {
    nowMs += round(within(40, 900));
    if (chance(0.45)) {
      const dial = [...DIALS, "ersMode"][Math.floor(random() * (DIALS.length + 1))];
      tuner[dial] = dial === "ersMode" ? ["PSH", "RAC", "BAL", "LIC", "CHR"][Math.floor(random() * 5)]
        : dial.endsWith("Pct") ? round(within(1, 60), 1) : dial.endsWith("Kw") ? Math.floor(within(0, 200)) : dial === "engineMap" ? Math.floor(within(1, 8)) : Math.floor(within(0, 9));
    }
    const sign = { open: chance(0.3), available: chance(0.4), queued: chance(0.4) };
    const t = {
      gear: Math.floor(within(-1, 9)), rpm: round(within(6000, 12900)), speedKmh: round(within(0, 340)), currentLapTimeMs: nowMs,
      tireTempsC: [0, 1, 2, 3].map(() => round(within(20, 140), 1)), tireOptimalTempC: [75, 100],
    };
    display.update({
      ...t, overtakingRules: onStraights ? "straight-mode-2026" : "drs-rear", activeAeroMode: "Z_MODE", liveTuner: { ...tuner },
      f12026: { hasDrs: true, CHANGED_DRS_OPEN: sign.open, drsAvailable: sign.available, drsQueued: sign.queued },
    } as unknown as CarTelemetry, nowMs, { deltaMs: null });
    return { car: t, sign, tuner: { ...tuner }, nowMs, page: canvas.page };
  });
  return { onStraights, frames };
}

process.stdout.write(JSON.stringify({ cars: [armsOf(), armsOf(), armsOf()], wheels: [wheelOf(true), wheelOf(false)] }));
