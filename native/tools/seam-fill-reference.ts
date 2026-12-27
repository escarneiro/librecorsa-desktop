/**
 * What the web's `fillRoadSeams` (src/lib/render/seam-fill.ts) lays under a converted circuit's road edges, for
 * tests/seam_fill_test.cpp: the model loaded by Three.js's GLTFLoader as the game loads a circuit, then filled. For
 * each strip mesh it adds, in order: its name, its `Track_Model` (by order), its material, and hashes of its positions,
 * normals, picture places and triangles.
 *
 * The cases:
 * - `tests/seam_models.glb`, written here from a fixed seed: small made-up roads side by side, each with what the
 *   filler meets on a real circuit. Gaps of a few millimetres to tens of centimetres between the asphalt and the terrain
 *   beside it, terrain a little over, level with and under the asphalt's edge, or none (a drop); kerbs, wall tops,
 *   paved ground in another material, decals, grooves, see-through and drifting layers it must not take, a stand in
 *   the road's material that isn't flat, asphalt kept as built (`keepShape`), holes in the asphalt and asphalt split
 *   over two meshes; positions, normals and picture places stored as whole numbers (KHR_mesh_quantization) or none,
 *   meshes of two parts, a mesh two nodes draw, turned and scaled nodes, two `Track_Model`s. Filled with the lap's
 *   points (some roads off it), with every edge, with other road materials, and with none.
 * - The Test Pad's made-up model (tools/pad-model.ts) fitted to its ground (fit-visual-road.ts), then filled along the
 *   lap as the scene builder fills it (every sample, half its width and 15 m more).
 *
 * From the repository's root:
 *   npx tsx native/tools/seam-fill-reference.ts > native/tests/seam_fill_reference.json
 * For a circuit of one's own (never commit what comes of a mod):
 *   CIRCUIT=path/to/track_data.json MODEL=path/to.glb npx tsx native/tools/seam-fill-reference.ts > that.json
 */
import * as THREE from "three";
import { readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { TrackColliderQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { fitVisualRoad } from "../../src/lib/render/fit-visual-road";
import { fillRoadSeams } from "../../src/lib/render/seam-fill";
import { getActiveSurfaceTable, getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";

/** FNV-1a over the values' bytes */
function hashOf(values: ArrayBufferView): number {
  const bytes = new Uint8Array(values.buffer, values.byteOffset, values.byteLength);
  let h = 0x811c9dc5;
  for (const b of bytes) h = Math.imul(h ^ b, 0x01000193) >>> 0;
  return h;
}

async function load(glb: Buffer): Promise<THREE.Group> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // No pictures in Node, and the filler needs none: the texture extensions are left out and every texture is a blank one
  const callbacks = (loader as unknown as { pluginCallbacks: ((parser: unknown) => { name?: string })[] }).pluginCallbacks;
  const named = (cb: (parser: unknown) => { name?: string }) => {
    try {
      return cb({ json: {}, options: {} }).name ?? "";
    } catch {
      return "";
    }
  };
  (loader as unknown as { pluginCallbacks: unknown[] }).pluginCallbacks = callbacks.filter((cb) => !/texture/i.test(named(cb)));
  loader.register((parser) => {
    (parser as unknown as { loadTexture: () => Promise<THREE.Texture> }).loadTexture = () => Promise.resolve(new THREE.Texture());
    return { name: "no-pictures" } as never;
  });
  const root = (await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "")).scene;
  root.name = "CircuitTrack";
  root.updateMatrixWorld(true);
  return root;
}

type Lap = { x: number; z: number; reach: number }[];

/** Fills `root`, and what it added */
function filled(root: THREE.Object3D, roadMaterials: string[], lap?: Lap) {
  const models: THREE.Object3D[] = [];
  root.traverse((o) => {
    if (o.name === "Track_Model") models.push(o);
  });
  const before = new Set<THREE.Object3D>();
  root.traverse((o) => before.add(o));
  const laid = fillRoadSeams(root, roadMaterials, lap ? { lap } : {});
  const storedNormals = (name: string) => {
    const host = before.has(root.getObjectByName(name)!) ? (root.getObjectByName(name) as THREE.Mesh) : null;
    const normal = host?.geometry.getAttribute("normal") as THREE.BufferAttribute | THREE.InterleavedBufferAttribute | undefined;
    if (!normal) return null;
    const out: number[] = [];
    // As the filler reads them
    for (let i = 0; i < normal.count; i++) for (let c = 0; c < 3; c++) out.push(normal.getComponent(i, c));
    return out;
  };
  const meshes: unknown[] = [];
  root.traverse((o) => {
    if (before.has(o) || !(o instanceof THREE.Mesh)) return;
    const g = o.geometry;
    const uv = g.getAttribute("uv");
    meshes.push({
      name: o.name,
      model: models.indexOf(o.parent!),
      material: (o.material as THREE.Material).name,
      count: g.getAttribute("position").count,
      triangles: g.index!.count / 3,
      positions: hashOf(g.getAttribute("position").array as Float32Array),
      normals: hashOf(g.getAttribute("normal").array as Float32Array),
      uvs: uv ? hashOf(uv.array as Float32Array) : null,
      indices: hashOf(Uint32Array.from(g.index!.array)),
      // NORMALS=1: the stored normals of the surface it is drawn as, as Three.js decoded them, for a circuit of one's
      // own whose normals meshopt decodes apart in the browser and here
      ...(process.env.NORMALS ? { hostNormals: storedNormals(o.name.replace(/_seam_fill$/, "")) } : {}),
      userData: o.userData,
    });
  });
  console.error(`${laid} pieces filled, ${meshes.length} strip meshes`);
  return { laid, meshes };
}

// ---- The made-up roads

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

interface Shape {
  position: number[];
  normal: number[];
  uv: number[];
  triangles: number[];
}
const emptyShape = (): Shape => ({ position: [], normal: [], uv: [], triangles: [] });

interface Part {
  shape: Shape;
  material: number;
  /** How the numbers are stored */
  positions?: "float" | "short";
  normals?: "float" | "byte";
  uvs?: "float" | "ushort" | "none";
  indexed?: boolean;
  drift?: boolean;
}
interface MadeNode {
  name: string;
  extras?: Record<string, unknown>;
  matrix?: THREE.Matrix4;
  parts?: Part[];
  /** Another node's mesh, drawn again */
  sameMeshAs?: string;
  children?: MadeNode[];
}

const MATERIALS = [
  { name: "plain" },
  { name: "asph" },
  { name: "asph2" },
  { name: "terrain" },
  { name: "grass" },
  { name: "kerb" },
  { name: "paving" },
  { name: "decal-paint" },
  { name: "blend", alphaMode: "BLEND" },
  { name: "cutout", alphaMode: "MASK" },
  { name: "cutout-none", alphaMode: "MASK", alphaCutoff: 0 },
  { name: "wall" },
];
const M = Object.fromEntries(MATERIALS.map((m, i) => [m.name, i])) as Record<string, number>;

/** Up, leaning a little by chance */
function upish(rnd: () => number): [number, number, number] {
  const v = new THREE.Vector3((rnd() - 0.5) * 0.3, 1, (rnd() - 0.5) * 0.3).normalize();
  return [v.x, v.y, v.z];
}

/**
 * A grid of rows along `s` (their places) and columns across (`lats` at each row), its points from `at(s, lat)`;
 * quads where `kept(row, column)`. `world` turns the points into the node's own space
 */
function grid(
  rows: number[],
  lats: (s: number) => number[],
  at: (s: number, lat: number) => [number, number, number],
  rnd: () => number,
  toLocal: THREE.Matrix4,
  kept: (row: number, column: number) => boolean = () => true
): Shape {
  const out = emptyShape();
  const width = lats(rows[0]).length;
  const v = new THREE.Vector3();
  for (const s of rows) {
    lats(s).forEach((lat, k) => {
      v.set(...at(s, lat)).applyMatrix4(toLocal);
      out.position.push(v.x, v.y, v.z);
      out.normal.push(...upish(rnd));
      out.uv.push(((s / 7) % 1 + 1) % 1, (k / (width - 1)) * 0.9 + 0.05);
    });
  }
  for (let r = 0; r + 1 < rows.length; r++) {
    for (let k = 0; k + 1 < width; k++) {
      if (!kept(r, k)) continue;
      const a = r * width + k;
      const b = a + 1;
      const d = a + width;
      const e = d + 1;
      if (rnd() < 0.5) out.triangles.push(a, d, e, a, e, b);
      else out.triangles.push(a, d, b, b, d, e);
    }
  }
  return out;
}

/** Rows from 0 to `length`, each `low` to `high` m on from the last */
function rowsTo(length: number, low: number, high: number, rnd: () => number): number[] {
  const out = [0];
  while (out[out.length - 1] < length) out.push(Math.min(length, out[out.length - 1] + low + rnd() * (high - low)));
  return out;
}

const CASES = 30;
const SPACING = 140;

/** The made-up model's nodes and each case's lap points, from the seed */
function madeUp(): { nodes: MadeNode[]; laps: Lap[] } {
  const rnd = random(20261221);
  const pick = <T>(list: readonly T[]) => list[Math.floor(rnd() * list.length)];
  const caseNodes: MadeNode[][] = [[], []];
  const laps: Lap[] = [];
  for (let k = 0; k < CASES; k++) {
    const nodes: MadeNode[] = [];
    // Where the case lies, and its group's own turn and scale (some none)
    const origin = new THREE.Vector3((k % 6) * SPACING, 0, Math.floor(k / 6) * SPACING);
    const group = new THREE.Matrix4();
    if (k % 3 !== 0) {
      group.compose(
        new THREE.Vector3(0, rnd() * 3, 0),
        new THREE.Quaternion().setFromEuler(new THREE.Euler((rnd() - 0.5) * 0.02, rnd() * Math.PI * 2, 0)),
        k % 3 === 2 ? new THREE.Vector3(1, 1, 1) : new THREE.Vector3(1 + rnd() * 0.2, 1, 1 + rnd() * 0.2)
      );
    }
    const second = k % 5 === 4;
    const length = 30 + rnd() * 50;
    const half = 3 + rnd() * 3;
    const cross = (rnd() - 0.5) * 0.12;
    const curve = rnd() * 6;
    const bend = 15 + rnd() * 30;
    const climb = (rnd() - 0.5) * 0.08;
    const zc = (s: number) => curve * Math.sin(s / bend);
    const yc = (s: number) => climb * s + 0.3 * Math.sin(s / 9);
    const roadAt = (s: number, lat: number, noise = 0): [number, number, number] => [s, yc(s) + cross * lat + noise, zc(s) + lat];
    const edgeY = (s: number, side: number) => yc(s) + cross * side * half;
    const toLocal = (m: THREE.Matrix4) => m.clone().invert();
    const identity = new THREE.Matrix4();

    // The asphalt, over one mesh or two meeting at a row, some quads left out (a hole)
    const rows = rowsTo(length, 0.3, 5, rnd);
    const columns = 2 + Math.floor(rnd() * 5);
    const lats = () => Array.from({ length: columns + 1 }, (_, j) => -half + (2 * half * j) / columns);
    const noise = new Map<string, number>();
    const noisy = (s: number, lat: number) => {
      const key = `${s}:${lat}`;
      if (!noise.has(key)) noise.set(key, (rnd() - 0.5) * 0.01);
      return noise.get(key)!;
    };
    const split = rows.length > 4 && rnd() < 0.6 ? 1 + Math.floor(rnd() * (rows.length - 2)) : rows.length - 1;
    const hole = rnd() < 0.4 ? [Math.floor(rnd() * split), Math.floor(rnd() * columns)] : null;
    const roadMaterial = rnd() < 0.8 ? M.asph : M.asph2;
    nodes.push({
      name: `Road_${k}`,
      parts: [{
        shape: grid(rows.slice(0, split + 1), lats, (s, lat) => roadAt(s, lat, noisy(s, lat)), rnd, identity, (r, c) => !hole || r !== hole[0] || c !== hole[1]),
        material: roadMaterial,
        indexed: rnd() < 0.85,
        normals: rnd() < 0.5 ? "byte" : "float",
        uvs: pick(["float", "float", "ushort", "none"] as const),
      }],
    });
    if (split < rows.length - 1) {
      const quantized = rnd() < 0.4;
      const scale = new THREE.Matrix4().compose(new THREE.Vector3(length / 2, 0, 0), new THREE.Quaternion(), new THREE.Vector3(length, length, length));
      nodes.push({
        name: `Road_${k}_b`,
        matrix: quantized ? scale : undefined,
        parts: [{
          shape: grid(rows.slice(split), lats, (s, lat) => roadAt(s, lat, noisy(s, lat)), rnd, quantized ? toLocal(scale) : identity),
          material: roadMaterial,
          positions: quantized ? "short" : "float",
        }],
      });
    }

    // Terrain beside it, each side its own: the gap and how far over or under the edge, by stretches of the road
    for (const side of [-1, 1]) {
      const stretch = 4 + rnd() * 12;
      const gaps = [0, 0, 0.003, 0.01, 0.025, 0.06, 0.2, -0.05];
      const steps = [0, 0, 0.001, 0.0015, 0.004, 0.03, -0.005, -0.015, -0.03, -0.1];
      const chosen = new Map<number, { gap: number; dy: number; none: boolean }>();
      const at = (s: number) => {
        const n = Math.floor(s / stretch);
        if (!chosen.has(n)) chosen.set(n, { gap: pick(gaps), dy: pick(steps), none: rnd() < 0.12 });
        return chosen.get(n)!;
      };
      const width = 2 + rnd() * 6;
      const outSlope = (rnd() - 0.5) * 0.3;
      const terrainRows = rowsTo(length, 0.5, 4, rnd);
      const across = 1 + Math.floor(rnd() * 3);
      const turned = rnd() < 0.4;
      // Positions as whole numbers need the node to scale them up: the points lie within -1..1 of it
      const quantized = !turned && rnd() < 0.3;
      const matrix = quantized
        ? new THREE.Matrix4().compose(new THREE.Vector3(length / 2, 0, 0), new THREE.Quaternion(), new THREE.Vector3(length, length, length))
        : turned
        ? new THREE.Matrix4().compose(
            new THREE.Vector3(rnd() * 4, rnd(), rnd() * 4),
            new THREE.Quaternion().setFromEuler(new THREE.Euler(0, rnd() * 6, 0)),
            new THREE.Vector3(1 + rnd() * 0.5, 0.5 + rnd(), 1)
          )
        : undefined;
      const local = matrix ? toLocal(matrix) : identity;
      const shape = grid(
        terrainRows,
        (s) => Array.from({ length: across + 1 }, (_, j) => side * (half + at(s).gap + (width * j) / across)),
        (s, lat) => {
          const d = Math.abs(lat) - half - at(s).gap;
          return [s, edgeY(s, side) + at(s).dy + outSlope * d, zc(s) + lat];
        },
        rnd,
        local,
        (r) => !at(terrainRows[r]).none && !at(terrainRows[r + 1]).none
      );
      // Two parts (terrain and grass) for some, a mesh of one for others
      const twoParts = rnd() < 0.3;
      const cut = Math.floor(shape.triangles.length / 6) * 3;
      const parts: Part[] = twoParts
        ? [
            { shape: { ...shape, triangles: shape.triangles.slice(0, cut) }, material: M.terrain },
            { shape: { ...shape, triangles: shape.triangles.slice(cut) }, material: M.grass, normals: "byte" },
          ]
        : [{
            shape,
            material: pick([M.terrain, M.grass, M.paving]),
            positions: quantized ? "short" : "float",
            normals: rnd() < 0.5 ? "byte" : "float",
            uvs: pick(["float", "ushort", "none"] as const),
            indexed: rnd() < 0.8,
          }];
      nodes.push({ name: side < 0 ? `Terrain_Left_${k}` : `Terrain_Right_${k}`, matrix, parts });
    }

    // What else lies by the edge: each by chance
    const strip = (name: string, material: number, side: number, near: number, far: number, lift: number, extras?: Record<string, unknown>, part?: Partial<Part>) => {
      const s0 = rnd() * length * 0.6;
      const s1 = Math.min(length, s0 + 4 + rnd() * 20);
      nodes.push({
        name,
        extras,
        parts: [{
          shape: grid(rowsTo(s1 - s0, 0.5, 3, rnd).map((s) => s + s0), () => [side * (half + near), side * (half + far)], (s, lat) => [s, edgeY(s, side) + lift, zc(s) + lat], rnd, identity),
          material,
          ...part,
        }],
      });
    };
    const side = () => (rnd() < 0.5 ? -1 : 1);
    if (rnd() < 0.4) strip(`Kerb_${k}`, M.kerb, side(), 0, 1, 0.05);
    if (rnd() < 0.3) strip(`Kerb_Low_${k}`, M.kerb, side(), -0.1, 0.8, 0.003);
    if (rnd() < 0.3) strip(`Wall_Top_${k}`, M.wall, side(), 0.15, 0.3, 0.3);
    if (rnd() < 0.3) strip(`Decal_${k}`, M["decal-paint"], side(), -0.2, 0.4, 0.001, { decal: true });
    if (rnd() < 0.3) strip(`Groove_${k}`, M.asph, side(), -0.5, 0.3, 0.0005, { groove: true });
    if (rnd() < 0.3) strip(`Blend_${k}`, M.blend, side(), -0.1, 0.5, -0.002);
    if (rnd() < 0.3) strip(`Cutout_${k}`, M.cutout, side(), -0.1, 0.5, -0.002);
    if (rnd() < 0.3) strip(`Cutout_None_${k}`, M["cutout-none"], side(), -0.1, 0.5, -0.003);
    if (rnd() < 0.3) strip(`Drift_${k}`, M.terrain, side(), 0, 0.6, -0.001, undefined, { drift: true });
    if (rnd() < 0.3) strip(`Said_Blend_${k}`, M.terrain, side(), 0, 0.6, -0.002, { alphaMode: "BLEND" });
    if (rnd() < 0.25) strip(`Paddock_${k}`, M.paving, side(), 0.02, 6, -0.004);
    if (rnd() < 0.25) strip(`Kept_Asphalt_${k}`, roadMaterial, side(), 0.01, 1.5, -0.004, { keepShape: true });
    if (rnd() < 0.2) strip(`Asphalt_Apron_${k}`, roadMaterial, side(), 0.03, 2, -0.006);
    if (rnd() < 0.25) {
      // A stand in the road's material: steep faces by the edge
      const sd = side();
      const s0 = rnd() * length * 0.5;
      nodes.push({
        name: `Stand_${k}`,
        parts: [{
          shape: grid([s0, s0 + 6, s0 + 12], () => [sd * (half + 0.05), sd * (half + 0.4), sd * (half + 0.8)], (s, lat) => [s, edgeY(s, sd) - 0.3 + (Math.abs(lat) - half) * 3, zc(s) + lat], rnd, identity),
          material: roadMaterial,
        }],
      });
    }
    if (rnd() < 0.25) {
      // A patch two nodes draw, both by the edge
      const sd = side();
      const s0 = rnd() * length * 0.5;
      const shape = grid([0, 2, 4], () => [0, 0.6], (s, lat) => [s, -0.002, lat], rnd, identity);
      const place = (s: number) => new THREE.Matrix4().makeTranslation(s0 + s, edgeY(s0 + s, sd), zc(s0 + s) + sd * (half + 0.01) - (sd < 0 ? 0.6 : 0));
      nodes.push({ name: `Patch_${k}`, matrix: place(0), parts: [{ shape, material: M.paving }] });
      nodes.push({ name: `Patch_${k}_again`, matrix: place(5), sameMeshAs: `Patch_${k}` });
    }

    // The case's group, in the world
    const placed = new THREE.Matrix4().makeTranslation(origin.x, origin.y, origin.z).multiply(group);
    caseNodes[second ? 1 : 0].push({ name: `Case_${k}`, matrix: placed, children: nodes });
    // Its lap points (in the world: under the second `Track_Model`, its own place too), some cases off the lap, some
    // half on it
    const lap: Lap = [];
    const off = k % 7 === 3;
    const halfOn = k % 7 === 5;
    const toWorld = second ? SECOND.clone().multiply(placed) : placed;
    for (let s = 0; !off && s <= length; s += 5) {
      if (halfOn && s > length / 2) break;
      const p = new THREE.Vector3(...roadAt(s, 0)).applyMatrix4(toWorld);
      // Reaching less far than the game's 15 m past the road for some, so the lap's reach ends across the asphalt
      lap.push({ x: p.x, z: p.z, reach: k % 2 ? half + 15 : rnd() * (half + 6) });
    }
    laps.push(lap);
  }
  return {
    nodes: [
      { name: "Track_Model", children: caseNodes[0] },
      { name: "Layout", matrix: SECOND, children: [{ name: "Track_Model", children: caseNodes[1] }] },
    ],
    laps,
  };
}
/** Where the second `Track_Model`'s group lies */
const SECOND = new THREE.Matrix4().compose(new THREE.Vector3(-30, 2, 900), new THREE.Quaternion().setFromEuler(new THREE.Euler(0, 0.4, 0)), new THREE.Vector3(1, 1, 1));

/** The nodes as a GLB */
function glbOf(roots: MadeNode[]): Buffer {
  const chunks: Buffer[] = [];
  let size = 0;
  const bufferViews: Record<string, unknown>[] = [];
  const accessors: Record<string, unknown>[] = [];
  const view = (bytes: Buffer, stride?: number) => {
    while (size % 4) {
      chunks.push(Buffer.alloc(1));
      size++;
    }
    bufferViews.push({ buffer: 0, byteOffset: size, byteLength: bytes.length, ...(stride ? { byteStride: stride } : {}) });
    chunks.push(bytes);
    size += bytes.length;
    return bufferViews.length - 1;
  };
  const accessor = (a: Record<string, unknown>) => (accessors.push(a), accessors.length - 1);
  const floats = (values: number[], n: number) => {
    const f = Float32Array.from(values);
    const extra: Record<string, unknown> = {};
    if (n === 3) {
      const min = [Infinity, Infinity, Infinity];
      const max = [-Infinity, -Infinity, -Infinity];
      f.forEach((v, i) => {
        min[i % 3] = Math.min(min[i % 3], v);
        max[i % 3] = Math.max(max[i % 3], v);
      });
      Object.assign(extra, { min, max });
    }
    return accessor({ bufferView: view(Buffer.from(f.buffer)), componentType: 5126, count: values.length / n, type: n === 3 ? "VEC3" : n === 2 ? "VEC2" : "SCALAR", ...extra });
  };
  const meshes: Record<string, unknown>[] = [];
  const meshOf = new Map<string, number>();
  const nodes: Record<string, unknown>[] = [];
  const primitive = (p: Part) => {
    const shape = p.shape;
    const count = shape.position.length / 3;
    const attributes: Record<string, number> = {};
    if (p.positions === "short") {
      // Whole numbers for fractions of the node's scale (the points must lie within -1..1), 4 to a vertex
      const whole = new Int16Array(count * 4);
      shape.position.forEach((v, i) => (whole[Math.floor(i / 3) * 4 + (i % 3)] = Math.round(Math.max(-1, Math.min(1, v)) * 32767)));
      attributes.POSITION = accessor({ bufferView: view(Buffer.from(whole.buffer), 8), componentType: 5122, normalized: true, count, type: "VEC3", min: [-1, -1, -1], max: [1, 1, 1] });
    } else attributes.POSITION = floats(shape.position, 3);
    if (p.normals === "byte") {
      const whole = new Int8Array(count * 4);
      shape.normal.forEach((v, i) => (whole[Math.floor(i / 3) * 4 + (i % 3)] = Math.round(v * 127)));
      attributes.NORMAL = accessor({ bufferView: view(Buffer.from(whole.buffer), 4), componentType: 5120, normalized: true, count, type: "VEC3" });
    } else attributes.NORMAL = floats(shape.normal, 3);
    if (p.uvs === "ushort") {
      const whole = Uint16Array.from(shape.uv.map((v) => Math.round(v * 65535)));
      attributes.TEXCOORD_0 = accessor({ bufferView: view(Buffer.from(whole.buffer)), componentType: 5123, normalized: true, count, type: "VEC2" });
    } else if (p.uvs !== "none") attributes.TEXCOORD_0 = floats(shape.uv, 2);
    if (p.drift) attributes._DRIFT = floats(Array.from({ length: count }, () => 0.5 / 16), 1);
    const out: Record<string, unknown> = { attributes, material: p.material };
    if (p.indexed === false) {
      // Every triangle's corners of its own
      const flat = emptyShape();
      for (const t of shape.triangles) {
        flat.position.push(...shape.position.slice(t * 3, t * 3 + 3));
        flat.normal.push(...shape.normal.slice(t * 3, t * 3 + 3));
        flat.uv.push(...shape.uv.slice(t * 2, t * 2 + 2));
      }
      return primitive({ ...p, shape: { ...flat, triangles: flat.position.map((_, i) => i).filter((i) => i < flat.position.length / 3) }, indexed: undefined, unindexed: true } as Part & { unindexed: boolean });
    }
    if (!(p as Part & { unindexed?: boolean }).unindexed) {
      out.indices = accessor({ bufferView: view(Buffer.from(Uint32Array.from(shape.triangles).buffer)), componentType: 5125, count: shape.triangles.length, type: "SCALAR" });
    }
    return out;
  };
  const add = (n: MadeNode): number => {
    const node: Record<string, unknown> = { name: n.name };
    if (n.extras) node.extras = n.extras;
    if (n.matrix) node.matrix = n.matrix.elements.slice();
    if (n.parts) {
      meshes.push({ name: n.name, primitives: n.parts.map(primitive) });
      meshOf.set(n.name, meshes.length - 1);
      node.mesh = meshes.length - 1;
    }
    if (n.sameMeshAs) node.mesh = meshOf.get(n.sameMeshAs);
    const at = nodes.length;
    nodes.push(node);
    if (n.children?.length) node.children = n.children.map(add);
    return at;
  };
  const top = roots.map(add);
  const json: Record<string, unknown> = {
    asset: { version: "2.0" },
    extensionsUsed: ["KHR_mesh_quantization"],
    materials: MATERIALS.map(({ name, alphaMode, alphaCutoff }: { name: string; alphaMode?: string; alphaCutoff?: number }) => ({
      name,
      ...(alphaMode ? { alphaMode } : {}),
      ...(alphaCutoff !== undefined ? { alphaCutoff } : {}),
    })),
    meshes,
    nodes,
    scenes: [{ nodes: top }],
    scene: 0,
    bufferViews,
    accessors,
  };
  const binary = Buffer.concat(chunks);
  json.buffers = [{ byteLength: binary.length }];
  let text = Buffer.from(JSON.stringify(json));
  text = Buffer.concat([text, Buffer.alloc((4 - (text.length % 4)) % 4, 0x20)]);
  const bin = Buffer.concat([binary, Buffer.alloc((4 - (binary.length % 4)) % 4)]);
  const header = Buffer.alloc(12);
  header.writeUInt32LE(0x46546c67, 0);
  header.writeUInt32LE(2, 4);
  header.writeUInt32LE(12 + 8 + text.length + 8 + bin.length, 8);
  const chunk = (type: number, body: Buffer) => {
    const head = Buffer.alloc(8);
    head.writeUInt32LE(body.length, 0);
    head.writeUInt32LE(type, 4);
    return Buffer.concat([head, body]);
  };
  return Buffer.concat([header, chunk(0x4e4f534a, text), chunk(0x004e4942, bin)]);
}

const quiet = console.warn;
console.warn = (...args: unknown[]) => {
  if (typeof args[0] === "string" && args[0].includes("Ignoring primitive type .extras")) return;
  quiet(...args);
};

/** The lap as the scene builder gives it: every sample, half its width and 15 m more */
const lapOfTrack = (): Lap => getActiveTrackData().samples.map((p) => ({ x: p.position.x, z: p.position.z, reach: p.width / 2 + 15 }));

void (async () => {
  if (process.env.MODEL) {
    const circuit = resolve(process.env.CIRCUIT ?? "");
    const raw = JSON.parse(readFileSync(circuit, "utf8")) as RawTrackJson & { metadata: { mesh?: { roadMaterials?: string[] } } };
    setActiveTrack("own", raw);
    const file = resolve(process.env.MODEL);
    const roadMaterials = raw.metadata.mesh?.roadMaterials ?? [];
    const root = await load(readFileSync(file));
    const ground = TrackColliderQuery.fromTrackRoot(root, getActiveSurfaceTable(), { conformSurfaces: true });
    fitVisualRoad(root, ground, roadMaterials);
    const result = filled(root, roadMaterials, lapOfTrack());
    process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/seam-fill-reference.ts", cases: [{ circuit, file, fitted: true, trackLap: true, roadMaterials, ...result }] })}\n`);
    return;
  }
  const { nodes, laps } = madeUp();
  const glb = glbOf(nodes);
  writeFileSync("native/tests/seam_models.glb", glb);
  console.error(`native/tests/seam_models.glb: ${glb.length} bytes`);
  const lap = laps.flat();
  const cases: unknown[] = [];
  for (const [roadMaterials, withLap] of [
    [["asph", "asph2"], true],
    [["asph"], false],
    [["kerb", "paving"], false],
    [[], false],
  ] as const) {
    const root = await load(glb);
    cases.push({ roadMaterials, ...(withLap ? { lap } : {}), ...filled(root, [...roadMaterials], withLap ? lap : undefined) });
  }
  // The Test Pad's model, fitted to its ground and filled along its lap as the game fills it
  setActiveTrack("test_pad", JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson);
  const pad = await load(readFileSync("native/tests/pad_model.glb"));
  const ground = TrackColliderQuery.fromTrackRoot(pad, getActiveSurfaceTable(), { conformSurfaces: true });
  fitVisualRoad(pad, ground, ["asph"]);
  cases.push({ pad: true, fitted: true, trackLap: true, roadMaterials: ["asph"], ...filled(pad, ["asph"], lapOfTrack()) });
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/seam-fill-reference.ts", cases }, null, 1)}\n`);
})();
