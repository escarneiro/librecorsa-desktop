/**
 * What the web version's own code (src/lib/render/ported-wheel-dash.ts, ac-digital-items.ts, steering-display.ts and
 * car-ext-displays.ts, on Three.js) makes of the instruments in converted cars, for `tests/car_dash_test.cpp` to compare
 * the native one with: how the needles stand, which lights shine, and every rectangle and word painted on the screens.
 *
 * Until step 6.8 it is made with upstream's newer code: copy this file into `native/tools/` of a checkout of upstream's
 * main (with its packages installed), and run it there:
 *
 *   npx tsx native/tools/instruments-reference.ts > <this repository>/native/tests/car_dash_reference.json
 *
 * The cars are made up, by chance from a fixed seed, and written into the reference. For cars of one's own (never to be
 * committed): `MODELS=/path/a.glb:/path/b.glb npx tsx … > /tmp/own.json`, read by the test with
 * `LCD_DASH_REFERENCE=/tmp/own.json`.
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { setCabinBacklight } from "../../src/lib/render/cabin-backlight";
import { CarExtDisplays, formatOdometerText } from "../../src/lib/render/car-ext-displays";
import { parseCarExtFx } from "../../src/lib/render/car-ext-fx";
import type { CarExtFxFrameContext } from "../../src/lib/render/car-ext-fx-types";
import { PortedWheelDash } from "../../src/lib/render/ported-wheel-dash";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 20261223;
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

const NODES = [
  "ARROW_RPM", "ARROW_SPEED", "ARROW_FUEL", "NEEDLE.L", "Needle One", "STEP_1", "STEP_2", "STEP_3", "LED.4", "LED_5", "LED_6",
  "WARN_OIL", "WARN[2]", "GAUGE", "GAUGE_1", "DASH", "CAR",
];
const MATERIALS = ["led", "lamp_mat", "Dash", "wheel_lcd", "INT_DISPLAY", "glass", "carbon"];
const KINDS = ["speed", "rpm", "fuel", "water_temp", "oil_temp", "turbo", "gear"];
const TYPES = [
  "GEAR", "SPEED", "RPM", "FUEL", "LAPTIME", "BEST_LAP", "LAST_LAP", "CURRENT_LAP", "TC_LEVEL", "PERF", "PLACE_HOLDER", "WATER_TEMP",
  "POSITION_CAR",
];
const FONTS = ["digital_big", "Digital_mid", "f2004", "audi_vln_b", "arial_big", "e92_big"];
const SOURCES = ["always", "headlights", "brake", "fuel_low", "engine_stalled", "rpm", "turn_left", "water_temp", "abs", "extra_b"];

/** A made-up car with instruments, as scripts/cars/port_ac_car.py notes them */
function madeUpCar(variant: number): Buffer {
  const chunks: Buffer[] = [];
  let size = 0;
  const bufferViews: Json[] = [];
  const accessors: Json[] = [];
  const put = (bytes: Buffer) => {
    chunks.push(bytes, Buffer.alloc((4 - (bytes.length % 4)) % 4));
    bufferViews.push({ buffer: 0, byteOffset: size, byteLength: bytes.length });
    size += bytes.length + ((4 - (bytes.length % 4)) % 4);
    return bufferViews.length - 1;
  };
  const floats = (values: number[], type: string, each: number) => {
    const columns = Array.from({ length: each }, (_, i) => values.filter((_v, at) => at % each === i).map(Math.fround));
    accessors.push({
      bufferView: put(Buffer.from(Float32Array.from(values).buffer)), componentType: 5126, count: values.length / each, type,
      min: columns.map((c) => Math.min(...c)), max: columns.map((c) => Math.max(...c)),
    });
    return accessors.length - 1;
  };
  const materials: Json[] = Array.from({ length: 14 }, (_, i) => ({
    name: i < MATERIALS.length ? MATERIALS[i] : oneOf(MATERIALS.slice(0, 3)),
    pbrMetallicRoughness: { ...(chance(0.6) ? { baseColorTexture: { index: 0 } } : {}) },
    ...(MATERIALS[i] === "glass" ? { alphaMode: "BLEND" } : {}),
    ...(chance(0.3) ? { doubleSided: true } : {}),
    ...(chance(0.25) ? { emissiveFactor: [round(random()), 0.5, 0.25] } : {}),
    ...(chance(0.25) ? { emissiveTexture: { index: 1 } } : {}),
    ...(i > 6 && chance(0.2) || (i === 4 && variant === 7) ? { extensions: { KHR_materials_unlit: {} } } : {}),
  }));
  const nodes: Json[] = [];
  const meshes: Json[] = [];
  const add = (name: string, more: Json = {}, children: number[] = []) => {
    nodes.push({ name, ...more, ...(children.length ? { children } : {}) });
    return nodes.length - 1;
  };
  // A sheet across X and Y
  const sheet = (x: number, y: number, w: number, h: number, z: number, lean = 0) =>
    [x, y, z, x, y + h, z + lean, x + w, y + h, z + lean, x, y, z, x + w, y + h, z + lean, x + w, y, z];
  // Seen from the other side
  const turned = (at: number[]) => [0, 2, 1, 3, 5, 4].flatMap((i) => at.slice(3 * i, 3 * i + 3));
  const mesh = (sheets: { at: number[]; material: number }[]) => {
    meshes.push({
      primitives: sheets.map(({ at, material }) => ({
        attributes: {
          POSITION: floats(at, "VEC3", 3),
          NORMAL: floats(at.map((_, i) => (i % 3 === 2 ? -1 : 0)), "VEC3", 3),
          TEXCOORD_0: floats(at.filter((_, i) => i % 3 !== 2), "VEC2", 2),
        },
        material,
      })),
    });
    return meshes.length - 1;
  };
  const turn = () => new THREE.Quaternion().setFromEuler(new THREE.Euler(within(-1, 1), within(-1, 1), within(-3, 3))).toArray();
  const small = () => sheet(within(-0.05, 0), within(-0.05, 0), 0.05, 0.03, 0);
  const plain = () => Math.floor(within(0, 3)) + (chance(0.4) ? 7 : 0);
  const part = (children: number[] = []) =>
    add(oneOf(NODES), {
      ...(meshes.length > 2 && chance(0.15) ? { mesh: Math.floor(random() * 2) }
        : chance(0.85) ? { mesh: mesh(Array.from({ length: chance(0.25) ? 2 : 1 }, () => ({ at: small(), material: plain() }))) } : {}),
      translation: [round(within(-0.4, 0.4)), round(within(0.6, 1)), round(within(0.3, 0.8))],
      ...(chance(0.6) ? { rotation: turn() } : {}),
      ...(chance(0.15) ? { scale: [1.5, 1.5, 1.5] } : {}),
      ...(chance(0.08) ? { extras: { rawName: oneOf(NODES) } } : {}),
    }, children);
  const parts = (count: number) => Array.from({ length: count }, () => (chance(0.3) ? part([part(), part()]) : part()));

  // The wheel, with something for its texts to stand on: steps at several depths and heights
  const plates = Array.from({ length: 14 }, () => ({
    at: (chance(0.4) ? turned : (v: number[]) => v)(sheet(round(within(-0.12, -0.02)), round(within(-0.08, 0.05)), round(within(0.05, 0.15)), round(within(0.002, 0.03)), round(within(-0.002, 0.01)), round(within(-0.004, 0.004)))),
    material: oneOf([1, 2, 5, 6]),
  }));
  const screen = variant % 3 !== 2;
  const steer = add("STEER", { translation: [0.35, 0.9, 0.4], rotation: new THREE.Quaternion().setFromEuler(new THREE.Euler(0.4, 0, 0)).toArray() }, [
    add("RIM", { mesh: mesh(plates) }),
    ...(screen ? [
      add("SCREEN", { mesh: mesh([{ at: sheet(-0.045, -0.02, 0.09, 0.05, 0.001), material: 4 }, ...(chance(0.5) ? [{ at: small(), material: 3 }] : [])]) }),
      add("OVER", { mesh: mesh([{ at: sheet(-0.1, -0.1, 0.2, 0.2, -0.0005), material: 3 }]) }),
    ] : []),
    ...parts(4),
  ]);
  const inside = variant % 4 === 1;
  const body = add("BODY", {}, [...parts(12), ...(inside ? [steer] : [])]);
  const driver = add("DRIVER", {}, parts(1));
  const name = () => (chance(0.1) ? `${oneOf(NODES)}_7` : chance(0.1) ? oneOf(NODES).toLowerCase() : oneOf(NODES));
  const needles = Array.from({ length: 9 }, () => ({
    kind: oneOf(KINDS), node: name(), axis: chance(0.6) ? [0, 0, 1] : chance(0.2) ? [0, 0, 0] : [round(within(-1, 1)), round(within(-1, 1)), 0.5],
    minValue: chance(0.6) ? 0 : chance(0.4) ? -1 : 50, maxValue: oneOf([1, 1.05, 8, 60, 130, 330, 8000, 50]), minAngleDeg: round(within(-150, 90)), maxAngleDeg: round(within(-330, 330)),
  }));
  const indicators = Array.from({ length: 4 }, () => ({
    source: oneOf(SOURCES), ...(chance(0.8) ? { node: name() } : {}), ...(chance(0.4) ? { material: oneOf(["led", "LAMP_MAT"]) } : {}),
    color: [round(within(0, chance(0.3) ? 6 : 1)), round(random()), round(random())],
    ...(chance(0.5) ? { intensity: round(within(0.5, 5)) } : {}), ...(chance(0.4) ? { blinkHz: round(within(1, 6)) } : {}), ...(chance(0.2) ? { invert: true } : {}),
  }));
  const digitalItems = Array.from({ length: 14 }, () => {
    const type = oneOf(TYPES);
    return {
      attach: chance(0.5) ? "STEER" : "BODY",
      frame: new THREE.Matrix4().compose(
        new THREE.Vector3(within(-0.05, 0.05), within(-0.05, 0.05), 0), new THREE.Quaternion().setFromEuler(new THREE.Euler(within(-0.05, 0.05), 0, 0)), new THREE.Vector3(1, 1, 1),
      ).toArray(),
      type, position: [round(within(-0.04, 0.04)), round(within(-0.03, 0.03)), round(within(-0.002, 0.002))],
      size: chance(0.05) ? 0 : round(within(0.005, 0.04)), color: [round(random()), round(random() * 0.05), round(random()), chance(0.7) ? 1 : 0.5],
      intensity: oneOf([0.1, 1, 1.7, 4]), font: oneOf(FONTS), align: oneOf(["LEFT", "CENTER", "RIGHT"]),
      ...(type === "PLACE_HOLDER" && chance(0.9) ? { text: oneOf(["10 C", "-9.5", "TC:2", "HELP", "x°é7", ""]) } : {}),
      ...(chance(0.25) ? { prefix: oneOf(["P", "L ", "1/"]) } : {}), ...(chance(0.25) ? { postfix: oneOf(["%", " km", "°"]) } : {}),
      ...(chance(0.4) ? { decimals: Math.floor(within(0, 4)) } : {}), ...(chance(0.5) ? { depth: round(within(-0.002, 0.004), 5) } : {}),
    };
  });
  const revLeds = {
    leds: Array.from({ length: 5 }, (_, i) => ({ node: oneOf(["STEP_1", "STEP_2", "STEP_3", "LED.4", "LED_5", "LED_6", "NONE"]), rpm: 3000 + i * 1000, color: [round(random()), round(random()), round(random())] })),
    ...(chance(0.8) ? { blinkRpm: 7000 } : {}), ...(chance(0.7) ? { blinkHz: round(within(2, 12)) } : {}),
  };
  const car = add("CAR", {
    extras: {
      ...(variant === 5 ? {} : { wheelCentres: { WHEEL_LF: [0.8, 0.3, 1.3], WHEEL_LR: [0.8, 0.3, -1.4] } }),
      ...(variant === 10 ? {} : { digitalItems }), ...(variant === 11 ? {} : { revLeds }),
      extFx: { version: 1, emissives: [], instruments: { needles, indicators } },
    },
  }, [body, ...(inside ? [] : [steer]), driver]);
  const picture = put(Buffer.from("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==", "base64"));
  const binary = Buffer.concat(chunks);
  let text = Buffer.from(JSON.stringify({
    asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: [car] }], nodes, meshes, materials, bufferViews, accessors,
    extensionsUsed: ["KHR_materials_unlit"], images: [{ bufferView: picture, mimeType: "image/png" }],
    textures: [{ source: 0 }, { source: 0 }], buffers: [{ byteLength: binary.length }],
  }));
  text = Buffer.concat([text, Buffer.alloc((4 - (text.length % 4)) % 4, 0x20)]);
  const words = (...values: number[]) => {
    const out = Buffer.alloc(values.length * 4);
    values.forEach((v, i) => out.writeUInt32LE(v, i * 4));
    return out;
  };
  return Buffer.concat([words(0x46546c67, 2, 28 + text.length + binary.length), words(text.length, 0x4e4f534a), text, words(binary.length, 0x004e4942), binary]);
}

async function referenceOf(file: Buffer, frames: number): Promise<Json> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // Node has no pictures
  loader.register(() => ({ name: "reference", loadTexture: () => Promise.resolve(new THREE.Texture()) }) as never);
  const gltf = await loader.parseAsync(file.buffer.slice(file.byteOffset, file.byteOffset + file.byteLength) as ArrayBuffer, "");
  let car = gltf.scene.getObjectByName("CAR")!;
  gltf.scene.traverse((o) => { if (!car.userData.wheelCentres && o.userData.wheelCentres) car = o; });

  // Which node, and which part of it, everything is before the web takes the car apart
  const places = new Map<THREE.Mesh, { node: number; part: number }>();
  const nodeOf = new Map<THREE.Object3D, number>();
  const associations = gltf.parser.associations as Map<unknown, { nodes?: number }>;
  gltf.scene.traverse((o) => {
    const node = associations.get(o)?.nodes;
    if (node === undefined) return;
    nodeOf.set(o, node);
    if ((o as THREE.Mesh).isMesh) places.set(o as THREE.Mesh, { node, part: 0 });
    else if (gltf.parser.json.nodes[node].mesh !== undefined) {
      const own = o.children.filter((c) => (c as THREE.Mesh).isMesh && associations.get(c)?.nodes === undefined);
      own.forEach((c, part) => places.set(c as THREE.Mesh, { node, part }));
    }
  });
  const root = new THREE.Group();
  for (const name of ["BODY", "STEER", "DRIVER"]) {
    const node = gltf.scene.getObjectByName(name);
    if (node) root.add(node);
  }
  const steer = root.getObjectByName("STEER")!;
  steer.userData.revLeds = car.userData.revLeds;
  steer.userData.digitalItems = car.userData.digitalItems;
  root.updateMatrixWorld(true);
  const plain = new Map([...places.keys()].map((m) => [m, m.material]));
  const rest = new Map([...nodeOf.keys()].map((o) => [o, o.quaternion.clone()]));

  const revLights: [number, number] = [round(within(3000, 5000), 0), round(within(6500, 8500), 0)];
  const warn = console.warn;
  console.warn = () => {};
  const extFx = parseCarExtFx(car.userData.extFx);
  const displays = extFx ? new CarExtDisplays(root, { ...extFx, odometers: [], displays: [] }) : null;
  const dash = PortedWheelDash.from(root, revLights)!;
  console.warn = warn;
  root.updateMatrixWorld(true);

  const items: { mesh: THREE.Mesh; canvas: Canvas }[] = [];
  root.traverse((o) => {
    if (!o.name.startsWith("AC_ITEM_")) return;
    const mesh = o.children[0] as THREE.Mesh;
    items.push({ mesh, canvas: (mesh.material as THREE.MeshBasicMaterial).map!.image as never });
  });
  // As the list has them: those on the wheel come after the body's in the tree
  const order = (car.userData.digitalItems ?? []) as { attach: string }[];
  const sorted: typeof items = [];
  const onWheel = items.filter((i) => i.mesh.parent!.parent === steer);
  const onBody = items.filter((i) => i.mesh.parent!.parent !== steer);
  for (const item of order.filter((i) => (i as unknown as { size: number }).size > 0)) sorted.push((item.attach === "BODY" ? onBody : onWheel).shift()!);
  const texts = sorted.map(({ mesh, canvas }) => {
    const at = mesh.geometry.getAttribute("position");
    const uv = mesh.geometry.getAttribute("uv");
    const corner = (u: number, v: number) => {
      for (let i = 0; i < at.count; i++)
        if (uv.getX(i) === u && uv.getY(i) === 1 - v) return new THREE.Vector3().fromBufferAttribute(at, i).applyMatrix4(mesh.matrixWorld).toArray();
      throw new Error("no such corner");
    };
    return { corners: [corner(0, 0), corner(0, 1), corner(1, 1), corner(1, 0)], opacity: (mesh.material as THREE.MeshBasicMaterial).opacity, size: [canvas.width, canvas.height] };
  });
  const lcd = [...places].find(([m]) => ((m.material as THREE.MeshStandardMaterial).emissiveMap?.image as unknown) instanceof Canvas);
  const screen = lcd ? {
    ...lcd[1], uv: Array.from((lcd[0].geometry.index ? lcd[0].geometry.toNonIndexed() : lcd[0].geometry).getAttribute("uv").array as Float32Array),
    hidden: [...places].filter(([m]) => !m.visible).map(([, p]) => [p.node, p.part]),
  } : null;

  const switches = { a: false, b: false, c: false, d: false, e: false, f: false, g: false, h: false };
  const ctx: CarExtFxFrameContext = {
    dtS: 1 / 60, nowS: 0, headlightsOn: false, highBeamOn: false, sunElevationDeg: 35, rainIntensity: 0, wiperPhase: 0,
    wiperActive: false, turnLeft: false, turnRight: false, hazard: false, extraSwitches: switches, opponent: false,
  };
  const out: Json[] = [];
  let nowMs = 0;
  const last = new Map<Canvas, unknown>();
  const fresh = (canvas: Canvas) => {
    // Only when it was painted anew
    if (last.get(canvas) === canvas.page) return null;
    last.set(canvas, canvas.page);
    return canvas.page;
  };
  for (let i = 0; i < frames; i++) {
    const t = {
      brake: chance(0.5) ? 0 : 1, throttle: chance(0.3) ? 0 : round(random()), gear: Math.floor(within(-1, 7)), rpm: chance(0.3) ? round(within(6400, 9000)) : round(within(0, 9000)),
      speedKmh: round(within(0, 330)), turboBoostBar: round(within(0, 2.5)), fuelKg: round(within(0, 70)), engineStalled: chance(0.2),
      lapCount: Math.floor(within(0, 120)), currentLapTimeMs: chance(0.1) ? 0 : round(within(0, 700000), 2), bestLapTimeMs: chance(0.3) ? null : round(within(50000, 90000), 1),
      lastLapTimeMs: chance(0.3) ? null : round(within(50000, 90000), 1), tireTempsC: [0, 1, 2, 3].map(() => round(within(20, 140), 1)),
      tireOptimalTempC: chance(0.2) ? null : chance(0.1) ? [90, 90] : [round(within(60, 80), 0), round(within(85, 110), 0)], deltaMs: chance(0.25) ? null : chance(0.3) ? round(within(-90, 90), 1) : round(within(-9000, 9000), 1),
      tcLevel: chance(0.2) ? null : Math.floor(within(0, 13)),
    };
    const around = { headlights: chance(0.3), turnLeft: chance(0.3), sun: round(within(-20, 40)), switches: Object.keys(switches).map(() => chance(0.4)) };
    const seconds = round(within(0.004, 0.09));
    nowMs += seconds * 1000;
    ctx.dtS = seconds;
    ctx.nowS = nowMs / 1000;
    ctx.headlightsOn = around.headlights;
    ctx.turnLeft = around.turnLeft;
    ctx.sunElevationDeg = around.sun;
    Object.keys(switches).forEach((k, n) => { switches[k as "a"] = around.switches[n]; });
    const telemetry = {
      ...t, tireSlipRatio: [0, 0, 0, 0], pit: { limiterOn: false }, mgukPowerKw: 0, activeAeroMode: "Z_MODE", tireOptimalTempC: t.tireOptimalTempC ?? undefined,
      liveTuner: t.tcLevel === null ? undefined : { tcLevel: t.tcLevel },
    } as unknown as CarTelemetry;
    // From far off, as it leaves small steps out
    setCabinBacklight(around.sun > 5 ? -90 : 90);
    setCabinBacklight(around.sun);
    displays?.update(telemetry, ctx);
    // The popup for a changed dial covers the page: the wheel is told of none
    dash.update({ ...telemetry, liveTuner: screen ? undefined : telemetry.liveTuner } as CarTelemetry, nowMs, { deltaMs: t.deltaMs });
    if (screen) t.tcLevel = null;
    const needles: unknown[] = [];
    for (const [o, node] of nodeOf) {
      if (o.quaternion.equals(rest.get(o)!)) continue;
      o.updateMatrix();
      needles.push([node, ...o.matrix.elements]);
    }
    const lights: unknown[] = [];
    for (const [mesh, { node, part }] of places) {
      const m = mesh.material as THREE.MeshStandardMaterial;
      if (m === plain.get(mesh)) continue;
      lights.push([node, part, ...m.emissive.toArray().map((c) => c * m.emissiveIntensity), m.emissiveMap ? 1 : 0]);
    }
    out.push({
      car: t, around, seconds, needles, lights,
      colours: sorted.map((s) => (s.mesh.material as THREE.MeshBasicMaterial).color.toArray()), pages: sorted.map((s) => fresh(s.canvas)),
      wheel: lcd ? fresh((lcd[0].material as THREE.MeshStandardMaterial).emissiveMap!.image as unknown as Canvas) : null,
    });
  }
  // The web leaves a dial's curve out, and goes straight from its first value to its last
  const curved = (car.userData.extFx?.instruments?.needles ?? []).filter((n: Json) => n.curve).map((n: Json) => n.node);
  return { revLights, texts, screen, curved, frames: out };
}

async function main(): Promise<void> {
  const cars: Json[] = [];
  if (process.env.MODELS) {
    for (const file of process.env.MODELS.split(":")) cars.push({ file, ...(await referenceOf(readFileSync(file), 40)) });
  } else {
    for (let variant = 0; variant < 30; variant++) {
      const glb = madeUpCar(variant);
      cars.push({ glb: glb.toString("base64"), ...(await referenceOf(glb, 8)) });
    }
  }
  const odometer = Array.from({ length: 40 }, () => {
    const km = round(within(0, oneOf([3, 200, 30000, 2e7])), 3);
    const digits = Math.floor(within(4, 9));
    const units = chance(0.5) ? "mi" : "km";
    return { km, digits, units, text: formatOdometerText(km, units, digits) };
  });
  process.stdout.write(`${JSON.stringify({ cars, odometer })}\n`);
}
void main();
