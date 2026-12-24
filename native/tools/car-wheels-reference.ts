/**
 * How the web version makes a car's wheels ready and blurs their rims, for tests/car_wheels_test.cpp: alignWheelAxles
 * (src/lib/ported-car-model.ts, read from its source as it isn't exported), attachWheelBlur and updateWheelBlur
 * (render/wheel-blur.ts), tyreProfileRadii (render/tyre-shape.ts) and subdivideTyreTread (render/tyre-subdivide.ts) on
 * made-up models, and how far updateCorners (render/corner-rig.ts) draws a wheel turned in made-up drives.
 *
 * From the repository's root:
 *   npx tsx native/tools/car-wheels-reference.ts > native/tests/car_wheels_reference.json
 */
import { transformSync } from "esbuild";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { tyreAxle } from "../../src/lib/ported-car-model";
import { updateCorners } from "../../src/lib/render/corner-rig";
import { tyreProfileRadii } from "../../src/lib/render/tyre-shape";
import { subdivideTyreTread } from "../../src/lib/render/tyre-subdivide";
import { attachWheelBlur, updateWheelBlur, type WheelBlur } from "../../src/lib/render/wheel-blur";

let nowMs = 1000;
performance.now = () => nowMs;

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
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const count = (lo: number, hi: number) => lo + Math.floor(random() * (hi - lo + 1));
const pick = <T>(from: readonly T[]): T => from[Math.floor(random() * from.length)];

const WHEELS = ["WHEEL_RF", "WHEEL_LF", "WHEEL_RR", "WHEEL_LR"];
const source = readFileSync(join(process.cwd(), "src/lib/ported-car-model.ts"), "utf8");
const align = /\nfunction alignWheelAxles[\s\S]*?\n}\n/.exec(source);
if (!align) throw new Error("alignWheelAxles isn't there any more");
const alignWheelAxles = new Function("THREE", "tyreAxle", "WHEELS", `${transformSync(align[0], { loader: "ts" }).code}; return alignWheelAxles;`)(THREE, tyreAxle, WHEELS) as (scene: THREE.Object3D) => void;

interface Shape { positions: number[]; normals: number[]; uvs: number[]; index: number[] }

/** A ring profile [x, r] turned about x */
/** @param uneven moves every third place round it by this share of a segment */
function lathe(ring: [number, number][], segments: number, tilt: THREE.Matrix4, uneven = 0): Shape {
  const out: Shape = { positions: [], normals: [], uvs: [], index: [] };
  const v = new THREE.Vector3();
  for (let s = 0; s <= segments; s++)
    ring.forEach(([x, r], k) => {
      const a = (2 * Math.PI * (s + (s % 3 === 1 && s < segments ? uneven : 0))) / segments;
      v.set(x, r * Math.cos(a), r * Math.sin(a)).applyMatrix4(tilt);
      out.positions.push(v.x, v.y, v.z);
      v.set(0, Math.cos(a), Math.sin(a)).transformDirection(tilt);
      out.normals.push(v.x, v.y, v.z);
      out.uvs.push(s / segments, k / ring.length);
    });
  for (let s = 0; s < segments; s++)
    for (let k = 0; k + 1 < ring.length; k++) {
      const [a, b] = [s * ring.length + k, (s + 1) * ring.length + k];
      out.index.push(a, a + 1, b, b, a + 1, b + 1);
    }
  return out;
}

class Glb {
  chunks: Buffer[] = [];
  length = 0;
  bufferViews: unknown[] = [];
  accessors: unknown[] = [];
  view(bytes: Buffer): number {
    const pad = (4 - (this.length % 4)) % 4;
    this.chunks.push(Buffer.alloc(pad), bytes);
    this.bufferViews.push({ buffer: 0, byteOffset: this.length + pad, byteLength: bytes.length });
    this.length += pad + bytes.length;
    return this.bufferViews.length - 1;
  }
  accessor(numbers: number[], type: string, per: number): number {
    const data = type === "SCALAR" ? new Uint32Array(numbers) : new Float32Array(numbers);
    const bounds = type === "VEC3" ? { min: [-9, -9, -9], max: [9, 9, 9] } : {};
    return this.accessors.push({ bufferView: this.view(Buffer.from(data.buffer)), componentType: type === "SCALAR" ? 5125 : 5126, count: data.length / per, type, ...bounds }) - 1;
  }
  primitive(shape: Shape, material: number | undefined) {
    return {
      attributes: { POSITION: this.accessor(shape.positions, "VEC3", 3), NORMAL: this.accessor(shape.normals, "VEC3", 3), TEXCOORD_0: this.accessor(shape.uvs, "VEC2", 2) },
      indices: this.accessor(shape.index, "SCALAR", 1), ...(material === undefined ? {} : { material }),
    };
  }
  write(json: Record<string, unknown>): Buffer {
    const whole = { asset: { version: "2.0" }, scene: 0, accessors: this.accessors, bufferViews: this.bufferViews, buffers: [{ byteLength: this.length }], ...json };
    const pad = (b: Buffer, by: number) => Buffer.concat([b, Buffer.alloc((4 - (b.length % 4)) % 4, by)]);
    const text = pad(Buffer.from(JSON.stringify(whole)), 0x20);
    const bytes = pad(Buffer.concat(this.chunks), 0);
    const header = Buffer.alloc(20);
    header.write("glTF");
    header.writeUInt32LE(2, 4);
    header.writeUInt32LE(28 + text.length + bytes.length, 8);
    header.writeUInt32LE(text.length, 12);
    header.write("JSON", 16);
    const second = Buffer.alloc(8);
    second.writeUInt32LE(bytes.length, 0);
    second.write("BIN\0", 4);
    return Buffer.concat([header, text, second, bytes]);
  }
}

const PIXEL = Buffer.from("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==", "base64");
const NAMES = ["RIM", "spokes", "Rim_lip", "brake_disc", "DISK", "Caliper", "hubcap", "hub", "wheel_hub", "github", "nut", "Bolt_ring", "valve", "chrome", "alu", "upright", "tyre_logo", "rotor", "SUSP_arm"];

function makeModel(): { glb: Buffer; notes: Record<string, unknown> } {
  const glb = new Glb();
  const materials = NAMES.map((name) => ({
    name, ...(chance(0.25) ? { alphaMode: "BLEND" } : {}),
    pbrMetallicRoughness: { baseColorFactor: [random(), random(), random(), chance(0.5) ? 1 : between(0.2, 1)], ...(chance(0.4) ? { baseColorTexture: { index: 0 } } : {}) },
  }));
  const meshes: unknown[] = [];
  const nodes: Record<string, unknown>[] = [];
  const add = (node: Record<string, unknown>, parent?: number) => {
    nodes.push(node);
    if (parent !== undefined) ((nodes[parent].children ??= []) as number[]).push(nodes.length - 1);
    return nodes.length - 1;
  };
  const turn = (most: number) => new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-most, most), between(-most, most), between(-most, most))).toArray();
  const notes = chance(0.9) ? {
    wheelCentres: Object.fromEntries(WHEELS.map((w) => [w, [0, 0.3, 0]])),
    ...(chance(0.8) ? { tyreRadius: Object.fromEntries(WHEELS.filter(() => chance(0.9)).map((w) => [w.slice(6), between(0.28, 0.36)])) } : {}),
    ...(chance(0.8) ? { tyreHalfWidth: Object.fromEntries(WHEELS.map((w) => [w.slice(6), between(0.09, 0.17)])) } : {}),
  } : {};
  const root = add({ name: pick(["CAR", "car"]), extras: notes });
  const tilted = chance(0.6);
  const odd = chance(0.15);
  let shared: number | undefined;
  const part = (shape: Shape) => glb.primitive(shape, chance(0.95) ? Math.floor(random() * materials.length) : undefined);
  const rim = (tilt: THREE.Matrix4) => {
    const r = pick([0.2, 0.24, 0.31, 0.04]);
    return lathe([[between(-0.12, 0.1), r * 0.3], [between(-0.1, 0.13), r]], count(5, 9), tilt);
  };
  for (const w of WHEELS) {
    if (chance(0.05)) continue;
    const left = w[6] === "L";
    const wheel = add({ name: w, translation: [left ? 0.8 : -0.8, 0.31, w[7] === "F" ? 1.3 : -1.3], rotation: chance(0.3) ? new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 1, 0), left ? 0 : Math.PI).toArray() : [0, 0, 0, 1] }, root);
    const tilt = new THREE.Matrix4();
    if (tilted) tilt.makeRotationFromEuler(new THREE.Euler(0, between(-0.035, 0.035), between(-0.035, 0.035)));
    const R = between(0.3, 0.34);
    const bead = R * between(odd ? 0.3 : 0.6, 0.78);
    const h = between(0.08, 0.16);
    const s = bead + (R - bead) * between(0.4, 0.85);
    // One in the place of a node of its own under the wheel, or deeper, or none
    const place = () => (chance(0.7) ? {} : { translation: [between(-0.02, 0.02), 0, 0], ...(chance(0.5) ? { rotation: turn(0.02) } : {}), ...(chance(0.3) ? { scale: [1.02, 1.02, 1.02] } : {}) });
    const inner = chance(0.2) ? add({ name: "inner", ...place() }, wheel) : wheel;
    if (chance(0.95)) {
      const ring: [number, number][] = [[-h * 0.8, bead], [-h, 0.5 * (bead + s)], [-h * 0.97, s], [-h * 0.7, R], [0, R], [h * 0.7, R], [h * 0.97, s], [h, 0.5 * (bead + s)], [h * 0.8, bead]];
      meshes.push({ name: `${w}_TYRE_mesh`, primitives: [part(lathe(ring, pick([17, 20, 25, 72, 97]), tilt, pick([0, 0.55])))] });
      add({ name: `${w}_TYRE`, mesh: meshes.length - 1, ...(chance(0.5) ? {} : place()) }, inner);
    }
    for (let i = count(0, 3); i > 0; i--) {
      if (shared === undefined || chance(0.7)) {
        meshes.push({ name: pick(NAMES), primitives: Array.from({ length: count(1, 3) }, () => part(rim(tilt))) });
        shared = meshes.length - 1;
      }
      add({ name: pick(NAMES), mesh: shared, ...place() }, pick([wheel, inner]));
    }
    if (chance(0.5)) {
      const blur = add({ name: `${w}_RIMBLUR`, ...(chance(0.6) ? { extras: { hides: pick([[], [pick(NAMES), pick(NAMES), pick(NAMES)], [...NAMES]]) } } : {}) }, wheel);
      meshes.push({ name: "blur", primitives: Array.from({ length: count(1, 3) }, () => part(rim(tilt))) });
      if (chance(0.5)) nodes[blur].mesh = meshes.length - 1;
      else add({ name: "blurred", mesh: meshes.length - 1 }, blur);
    }
  }
  const image = glb.view(PIXEL);
  return { glb: glb.write({ scenes: [{ nodes: [0] }], nodes, meshes, materials, images: [{ bufferView: image, mimeType: "image/png" }], textures: [{ source: 0 }] }), notes };
}

const SPEEDS = [0, 3, 6.5, 6.8, 7.5, 8.4, 8.6, 8.68, 9.2, 10.4, 10.5, 60, -9, 8.7, 8.4, 8.2, 7.4, 6.9, 0];

async function model() {
  const { glb, notes } = makeModel();
  const loader = new GLTFLoader();
  loader.register(() => ({ name: "reference", loadTexture: () => Promise.resolve(new THREE.Texture()) }) as never);
  const gltf = await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "");
  const scene = gltf.scene;
  // Which node and part of the file each is
  const where = new Map<THREE.Object3D, [number, number]>();
  const file = gltf.parser.json as { nodes: { mesh?: number; children?: number[] }[]; meshes: { primitives: unknown[] }[]; scenes: { nodes: number[] }[] };
  const walk = (o: THREE.Object3D, n: number) => {
    const { mesh, children } = file.nodes[n];
    const parts = mesh === undefined ? 0 : file.meshes[mesh].primitives.length;
    if (parts === 1) where.set(o, [n, 0]);
    // Several are the first children of a group
    const own = parts > 1 ? parts : 0;
    for (let k = 0; k < own; k++) where.set(o.children[k], [n, k]);
    (children ?? []).forEach((c, k) => walk(o.children[own + k], c));
  };
  file.scenes[0].nodes.forEach((n, k) => walk(scene.children[k], n));
  scene.updateMatrixWorld(true);
  // A straightened wheel's meshes end right under it, out of the blurred rim's node, whose parts then always show in the
  // web: put back, so that the rest can be compared
  const rims = new Map<THREE.Object3D, THREE.Object3D>();
  scene.traverse((o) => {
    if (o.name.endsWith("_RIMBLUR")) o.traverse((part) => { if (part !== o && (part as THREE.Mesh).isMesh) rims.set(part, o); });
  });
  alignWheelAxles(scene);
  scene.updateMatrixWorld(true);
  for (const [part, rim] of rims) if (part.parent !== rim) rim.attach(part);
  const extras = notes as { tyreRadius?: Record<string, number>; tyreHalfWidth?: Record<string, number> };
  const wheels: Record<string, unknown> = {};
  const blurs: [string, WheelBlur][] = [];
  const spinsOf = new Map<string, THREE.Object3D>();
  for (const name of WHEELS) {
    const wheel = scene.getObjectByName(name);
    if (!wheel) continue;
    const spin = new THREE.Group();
    for (const child of [...wheel.children]) spin.add(child);
    wheel.add(spin);
    const side = name.slice(6);
    const tyre = spin.getObjectByName(`${name}_TYRE`) as THREE.Mesh | undefined;
    const radius = extras.tyreRadius?.[side] ?? 0.34;
    let made: unknown = null;
    if (tyre?.isMesh) {
      const section = tyreProfileRadii(tyre.geometry, radius);
      tyre.geometry = subdivideTyreTread(tyre.geometry);
      made = { at: where.get(tyre), radius, halfWidth: extras.tyreHalfWidth?.[side] ?? 0.16, section: [section.beadM, section.shoulderM, section.outerM] };
    }
    spinsOf.set(name, spin);
    wheels[side] = { tyre: made, disc: null };
  }
  scene.updateMatrixWorld(true);
  // A few corners of the triangles of every part, where they are now
  const parts: unknown[] = [];
  const v = new THREE.Vector3();
  for (const [o, at] of where) {
    const mesh = o as THREE.Mesh;
    const index = mesh.geometry.getIndex()!;
    const p = mesh.geometry.getAttribute("position");
    const n = mesh.geometry.getAttribute("normal");
    const uv = mesh.geometry.getAttribute("uv");
    const facing = new THREE.Matrix3().getNormalMatrix(mesh.matrixWorld);
    const corners: number[][] = [];
    for (let k = 0; k < index.count; k += Math.max(1, Math.floor(index.count / 8)) | 1) {
      const i = index.getX(k);
      const place = v.fromBufferAttribute(p, i).applyMatrix4(mesh.matrixWorld).toArray();
      corners.push([k, ...place, ...v.fromBufferAttribute(n, i).applyMatrix3(facing).normalize().toArray(), uv.getX(i), uv.getY(i)]);
    }
    parts.push({ at, indices: index.count, corners });
  }
  // Only now: where there is too little of a rim for a disc, attachWheelBlur puts its parts back where they don't belong
  for (const [name, spin] of spinsOf) {
    const side = name.slice(6);
    const radius = extras.tyreRadius?.[side] ?? 0.34;
    const blur = attachWheelBlur(spin, name, { isLeft: name[6] === "L", tyreRadiusM: radius, ownMaterials: true });
    let disc: unknown = null;
    if (blur) {
      blurs.push([side, blur]);
      if (blur.blurred.name.endsWith("_BLURDISC")) {
        const mesh = blur.blurred as THREE.Mesh;
        const m = mesh.material as THREE.MeshStandardMaterial;
        const p = mesh.geometry.getAttribute("position");
        const n = mesh.geometry.getAttribute("normal");
        const uv = mesh.geometry.getAttribute("uv");
        disc = {
          face: mesh.position.x, colour: m.color.toArray(), metalness: m.metalness, roughness: m.roughness,
          corners: Array.from(mesh.geometry.getIndex()!.array).filter((_, k) => k < 6 || k % 13 === 0).map((i) => [p.getX(i), p.getY(i), p.getZ(i), n.getX(i), n.getY(i), n.getZ(i), uv.getX(i), uv.getY(i)]),
        };
      }
    }
    Object.assign(wheels[side] as object, { disc });
  }
  // What is there of each part, at each speed, one after the other
  const own = new Map<THREE.Object3D, number>();
  for (const [o] of where) {
    const m = (o as THREE.Mesh).material as THREE.Material;
    own.set(o, blurs.flatMap(([, b]) => b.fade).find((f) => f.material === m)?.opacity ?? m.opacity);
  }
  const speeds = SPEEDS.map((speed) => {
    const amount = THREE.MathUtils.smoothstep(Math.abs(speed), 6.5, 10.5);
    const discs: Record<string, number> = {};
    for (const [side, blur] of blurs) {
      updateWheelBlur(blur, amount);
      if (blur.blurred.name.endsWith("_BLURDISC")) discs[side] = blur.blurred.visible ? ((blur.blurred as THREE.Mesh).material as THREE.Material).opacity : 0;
    }
    const shares: [number, number, number][] = [];
    for (const [o, at] of where) {
      let shown = true;
      for (let p: THREE.Object3D | null = o; p; p = p.parent) shown &&= p.visible;
      const share = shown ? ((o as THREE.Mesh).material as THREE.Material).opacity / own.get(o)! : 0;
      if (share !== 1) shares.push([...at, share]);
    }
    return { speed, shares, discs };
  });
  return { glb: glb.toString("base64"), wheels, parts, speeds };
}

function spins() {
  return Array.from({ length: 25 }, () => {
    const corner = { steer: new THREE.Group(), spin: new THREE.Group(), isFront: false, isLeft: true, restY: 0, tyre: null };
    let real = between(-10, 10);
    let speed = pick([0, 1, 20, 70, -5]);
    const frameMs = pick([1000 / 144, 1000 / 60, 1000 / 30]);
    return Array.from({ length: 60 }, () => {
      const seconds = (chance(0.05) ? 0 : chance(0.05) ? between(100, 400) : frameMs * between(0.8, 1.2)) / 1000;
      nowMs += seconds * 1000;
      if (chance(0.1)) speed = pick([0, between(-10, 10), between(0, 90)]);
      if (!chance(0.05)) real += (speed / 0.33) * seconds;
      updateCorners([corner] as never, 0, real, undefined, speed);
      return [real, speed, seconds, corner.spin.rotation.x];
    });
  });
}

void (async () => {
  const models = [];
  for (let i = 0; i < 24; i++) models.push(await model());
  process.stdout.write(JSON.stringify({ models, spins: spins() }, (_, v) => (typeof v === "number" ? Number(v.toPrecision(10)) : v)) + "\n");
})();
