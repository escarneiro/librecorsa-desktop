/**
 * What the web version's own code (src/lib/render/gt3-dash-display.ts, on Three.js) shows on the dashes of the GT3 cars
 * that come with the game, for `tests/gt3_dash_test.cpp` to compare the native one with: every rectangle and word of
 * their pages, how the pages lie on the screens, and the colours of the shift lights.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/gt3-dash-reference.ts > native/tests/gt3_dash_reference.json
 */
import * as THREE from "three";
import { setCabinBacklight } from "../../src/lib/render/cabin-backlight";
import { createLmdhWheelScreen, Gt3DashDisplay } from "../../src/lib/render/gt3-dash-display";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 20261231;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const oneOf = <T,>(of: readonly T[]): T => of[Math.floor(random() * of.length)];
const round = (v: number, digits = 2) => Number(v.toFixed(digits));
const whole = (lo: number, hi: number) => Math.floor(within(lo, hi + 1));

const coloured = (c: string) => /^#(..)(..)(..)$/.exec(c.length === 4 ? `#${[...c.slice(1)].map((d) => d + d).join("")}` : c)!.slice(1).map((v) => parseInt(v, 16));
/** Notes what is painted, in the page's units: [left, top, width, height, colour] and [x, y, words, size, widest, colour] */
class Canvas {
  width = 0;
  height = 0;
  page: unknown[] = [];
  draws = 0;
  private readonly ctx = new Context(this);
  getContext() { return this.ctx; }
}
class Context {
  fillStyle = "#000000";
  strokeStyle = "#000000";
  lineWidth = 1;
  font = "";
  textAlign = "";
  textBaseline = "";
  units: number[] = [];
  constructor(readonly canvas: Canvas) {}
  setTransform(a: number, _b: number, _c: number, d: number) { this.units = [this.canvas.width / a, this.canvas.height / d]; }
  /** In whole pixels, as the port has its letters */
  private size() { return Number(/^bold (\d+)(?:\.\d+)?px Arial, Helvetica, sans-serif$/.exec(this.font)![1]); }
  measureText(words: string) { return { width: words.length * this.size() * 0.6 }; }
  fillRect(x: number, y: number, w: number, h: number) {
    if (x === 0 && y === 0 && w === this.units[0] && h === this.units[1]) { this.canvas.page = []; this.canvas.draws++; }
    // Half black goes over the rectangle before it, which the port mixes itself
    const over = /^rgba\(0,0,0,([\d.]+)\)$/.exec(this.fillStyle);
    const before = over && (this.canvas.page.filter((s) => (s as unknown[]).length === 5).at(-1) as [number, number, number, number, number[]])[4];
    this.canvas.page.push([x, y, w, h, before ? before.map((c) => Math.round(c * (1 - Number(over![1])))) : coloured(this.fillStyle)]);
  }
  strokeRect(x: number, y: number, w: number, h: number) {
    const wide = this.lineWidth, half = wide / 2, c = coloured(this.strokeStyle);
    this.canvas.page.push([x - half, y - half, w + wide, wide, c], [x - half, y + h - half, w + wide, wide, c],
      [x - half, y + half, wide, h - wide, c], [x + w - half, y + half, wide, h - wide, c]);
  }
  fillText(words: string, x: number, y: number, widest = 0) {
    if (this.textAlign !== "center" || this.textBaseline !== "middle") throw new Error("another way to put words");
    this.canvas.page.push([x, y, words, this.size(), widest, coloured(this.fillStyle)]);
  }
}
(globalThis as Record<string, unknown>).document = { createElement: () => new Canvas() };

const CALLS = ["warning", "penalty", "lap_invalid", "disqualified", "info"];
const WORDS = ["Track limits · warning 2/3", "+5s time penalty", "Wall contact · lap deleted", "Disqualified"];
type Triangles = { at: number[]; uv: number[] };

/** A sheet of squares, turned, its picture from (u, v) on */
function sheet(nx: number, ny: number, wide: number, tall: number, at: THREE.Vector3, turn: THREE.Euler, uv: number[]): Triangles {
  const m = new THREE.Matrix4().makeRotationFromEuler(turn).setPosition(at);
  const out: Triangles = { at: [], uv: [] };
  const corner = (i: number, j: number) => {
    out.at.push(...new THREE.Vector3((i / nx - 0.5) * wide, (j / ny - 0.5) * tall, 0).applyMatrix4(m).toArray().map(Math.fround));
    out.uv.push(Math.fround(uv[0] + (i / nx) * uv[2]), Math.fround(uv[1] + (j / ny) * uv[3]));
  };
  for (let i = 0; i < nx; i++)
    for (let j = 0; j < ny; j++) for (const [a, b] of [[0, 0], [1, 1], [1, 0], [0, 0], [0, 1], [1, 1]]) corner(i + a, j + b);
  return out;
}
const many = (...of: Triangles[]): Triangles => ({ at: of.flatMap((t) => t.at), uv: of.flatMap((t) => t.uv) });

/** One of each lens's, whose twelve corners are alike */
const lensColours = (mesh: THREE.Mesh) => {
  const all = Array.from(mesh.geometry.getAttribute("color").array as Float32Array).map((c) => round(c, 5));
  return Array.from({ length: all.length / 36 }, (_, i) => {
    const one = all.slice(36 * i, 36 * i + 36);
    if (one.some((c, k) => c !== one[k % 3])) throw new Error("a lens of several colours");
    return one.slice(0, 3);
  });
};

// Three of each, and then the prototype's steering wheel
const cars = Array.from({ length: 16 }, (_, n) => {
  const kind = n >= 12 ? "lmdh" : (["amg", "lc", "bmw"] as const)[n % 3];
  const body = new THREE.Group();
  body.name = kind === "lmdh" ? "STEER" : "BODY";
  body.position.set(round(within(-0.1, 0.1)), 0, round(within(-0.1, 0.1)));
  const parts: { material: string; place: number[]; triangles: Triangles }[] = [];
  const meshes: THREE.Mesh[] = [];
  const add = (material: string, place: number[], triangles: Triangles) => {
    const g = new THREE.BufferGeometry();
    g.setAttribute("position", new THREE.BufferAttribute(new Float32Array(triangles.at), 3));
    g.setAttribute("uv", new THREE.BufferAttribute(new Float32Array(triangles.uv), 2));
    const m = new THREE.MeshStandardMaterial();
    m.name = material;
    const mesh = new THREE.Mesh(g, m);
    mesh.position.fromArray(place);
    body.add(mesh);
    meshes.push(mesh);
    parts.push({ material, place, triangles });
  };
  add("carbon", [0, 0, 0], sheet(1, 1, 0.3, 0.2, new THREE.Vector3(0.4, 0.8, 0.5), new THREE.Euler(), [0, 0, 1, 1]));
  const lean = new THREE.Euler(Math.PI + within(-0.3, 0.3), within(-0.3, 0.3), Math.PI);
  if (kind === "amg") {
    add("MI_Mercedes_AMG_GT3_Evo_Cockpit_Screen", [0, 0, 0], sheet(whole(1, 4), whole(1, 3), 0.118, 0.089, new THREE.Vector3(0.4, 0.77, 0.16), lean, [0, 0, 1, 1]));
    const count = n === 9 ? 7 : 10;
    const lenses = Array.from({ length: count }, (_x, i) => sheet(2, 1, 0.005, 0.006, new THREE.Vector3(0.35 + i * 0.0101, 0.823, 0.163), new THREE.Euler(0, Math.PI, 0), [0, 0, 1, 1]));
    add("MI_Mercedes_AMG_GT3_Evo_Interactive_Lights", [0, 0, 0], many(...lenses.sort(() => random() - 0.5)));
  } else if (kind === "lc") {
    add("dash_lcd_page", [0, 0, 0], sheet(whole(1, 3), 1, 0.128, 0.096, new THREE.Vector3(0.36, 0.8, 0.3), lean, [0, 0, 1, 1]));
  } else if (kind === "lmdh") {
    add("light_004", [0, 0, 0], sheet(whole(1, 4), whole(1, 3), 0.1016, 0.066, new THREE.Vector3(0.01, 0.03, -0.04), lean, [0, 0, 1, 1]));
    add("light_006", [0, 0, 0], sheet(1, 1, 0.01, 0.066, new THREE.Vector3(0.05, 0.03, -0.041), lean, [0, 0, 1, 1]));
  } else {
    const place = [round(within(-0.05, 0.05)), 0.01, 0];
    const at = (x: number, y: number, z: number) => new THREE.Vector3(x - place[0], y - place[1], z - place[2]);
    add("BMWMAT_Details_INT1", place, many(
      sheet(2, 2, 0.18, 0.12, at(0.311, 0.82, 0.36), new THREE.Euler(within(-0.2, 0.2), chance(0.5) ? Math.PI : 0, 0), [0.03, 0.79, 0.28, 0.19]),
      // Another part of the picture, and the same elsewhere in the car
      sheet(1, 1, 0.1, 0.1, at(0.3, 0.8, 0.36), new THREE.Euler(), [0.4, 0.2, 0.2, 0.2]),
      sheet(1, 1, 0.1, 0.1, at(0, 0.8, 0.36), new THREE.Euler(), [0.03, 0.79, 0.28, 0.19]),
    ));
  }
  const root = new THREE.Group();
  root.add(body);
  root.updateMatrixWorld(true);
  const revLights: [number, number] = [round(within(5000, 6500), 0), round(within(6600, 8600), 0)];
  setCabinBacklight(90);
  const dash = kind === "lmdh" ? createLmdhWheelScreen(body, revLights)! : new Gt3DashDisplay(root, revLights);

  const overlay = root.getObjectByName("LIVE_DASH_SCREEN") as THREE.Mesh | undefined;
  const screen = overlay ?? meshes[1];
  const geometry = screen.geometry;
  const material = screen.material as THREE.MeshStandardMaterial;
  const canvas = material.emissiveMap!.image as unknown as Canvas;
  const lights = kind === "amg" ? meshes[2] : null;

  let lap = whole(1, 3), fuel = round(within(20, 60)), now = 0, bias = 64, map = 1, tc = 3, abs = 3, last: number | null = null;
  let best: number | null = null;
  const frames = Array.from({ length: 45 }, () => {
    const seconds = round(within(0.004, 0.09), 4);
    now += seconds * 1000;
    fuel = round(Math.max(0, fuel - within(0, 0.3)));
    if (chance(0.06)) { lap++; last = round(within(60000, 130000), 0); best = Math.min(best ?? 1e9, last); }
    if (chance(0.02)) { lap = 1; fuel = 60; last = null; }
    if (chance(0.05)) bias = round(bias + 0.5, 1);
    if (chance(0.03)) map = whole(1, 5);
    if (chance(0.03)) tc = whole(0, 12);
    if (chance(0.03)) abs = whole(0, 12);
    const race = chance(0.5) ? { lap: whole(0, 9), position: whole(1, 20), yellow: chance(0.2) } : null;
    const hurt = () => (chance(0.6) ? 0 : round(random()));
    // Front left, front right, rear left, rear right
    const damage = chance(0.3) ? {
      front: hurt(), rear: hurt(), left: hurt(), right: hurt(), suspension: [hurt(), hurt(), hurt(), hurt()],
      punctured: [0, 1, 2, 3].map(() => chance(0.08)), overall: round(random() * (chance(0.5) ? 0.1 : 1)), terminal: chance(0.1),
    } : null;
    const t = {
      rpm: chance(0.3) ? round(within(revLights[1] - 200, revLights[1] + 500)) : round(within(0, revLights[1])), gear: whole(-1, 6), speedKmh: round(within(0, 300)),
      fuelKg: fuel, lapCount: lap, currentLapTimeMs: chance(0.1) ? 0 : round(within(0, 700000)), lastLapTimeMs: last, bestLapTimeMs: best,
      deltaMs: chance(0.3) ? null : chance(0.1) ? 0 : round(within(-3000, 3000), 1), tyres: [0, 1, 2, 3].map(() => whole(40, 130)),
      window: [75, 100], tc, abs, map, bias, tcWorks: chance(0.3), absWorks: chance(0.3), race, damage,
      call: chance(0.15) ? { kind: oneOf(CALLS), text: oneOf(WORDS) } : null,
    };
    const motor = kind !== "lmdh" ? {} : {
      wear: [0, 1, 2, 3].map(() => round(within(-5, 110))), charge: round(within(-2, 103)), motorKw: chance(0.2) ? round(within(-3, 3)) : round(within(-200, 200)),
    };
    const swapped = <T,>([fl, fr, rl, rr]: T[]) => [fr, fl, rr, rl];
    const before = canvas.draws;
    dash.update({
      ...t, tireWearPct: motor.wear, ersBatteryPercent: motor.charge, mgukPowerKw: motor.motorKw, tireTempsC: t.tyres, tireOptimalTempC: t.window, liveTuner: { tcLevel: tc, absLevel: abs, engineMap: map, brakeBiasPct: bias, ersMode: "RAC" },
      f12026: { tcActive: t.tcWorks, absActive: t.absWorks }, trackLimits: { message: t.call },
      race: race ? { ...race, damage: damage ? { ...damage, suspension: swapped(damage.suspension), punctured: swapped(damage.punctured) } : undefined } : undefined,
      practiceDamage: damage && !race ? { ...damage, suspension: swapped(damage.suspension), punctured: swapped(damage.punctured) } : undefined,
    } as unknown as CarTelemetry, now, { deltaMs: t.deltaMs });
    return {
      seconds, car: { ...t, ...motor }, page: canvas.draws > before ? canvas.page.map((s) => (s as unknown[]).map((v) => (typeof v === "number" ? round(v, 4) : v))) : null,
      lights: lights ? lensColours(lights) : null,
    };
  });
  return {
    kind, revLights, body: body.position.toArray(), parts, size: [canvas.width, canvas.height], overlay: Boolean(overlay),
    at: Array.from(geometry.getAttribute("position").array as Float32Array), uv: Array.from(geometry.getAttribute("uv").array as Float32Array),
    glow: material.emissiveIntensity, frames,
  };
});
process.stdout.write(`${JSON.stringify({ cars })}\n`);
