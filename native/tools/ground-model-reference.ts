/**
 * The ground the web reads from a circuit's model (`TrackColliderQuery.fromTrackRoot`), for tests/circuit_ground_test.cpp.
 * The models are made up and written here, byte by byte, loaded by Three.js's GLTFLoader as the game loads a circuit,
 * and read by the web's own code. They have what the reading looks at: the road collider named once, twice, nested, by
 * its mesh's name alone, or missing; surface extras of every kind on nodes, meshes and the scene, good and bad; colliders
 * that name a surface; meshes of several parts, meshes shared by nodes; turned, mirrored and sheared nodes, as
 * translation, rotation and scale or as a matrix; two scenes. Half are read as fitted (`conformSurfaces`, the fitting
 * itself left out: `skipConformPass`), which changes what the grass and kerbs do.
 *
 * For each model: its layers (name, road collider, surface named, triangles and a hash of their corners as the web keeps
 * them, in float32) and the ground under places all over it, by `query`, `queryMany` and `queryBase`.
 *
 * From the repository's root:
 *   npx tsx native/tools/ground-model-reference.ts > native/tests/circuit_ground_reference.json
 *
 * A circuit's own model instead, to check locally (`LCD_GROUND_REFERENCE=that.json` makes the test read it; never commit
 * one made of a mod): MODEL=path/to.glb FITTED=1 npx tsx native/tools/ground-model-reference.ts > that.json
 */
import * as THREE from "three";
import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { createGroundHit, TrackColliderQuery, type GroundHit } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { DEFAULT_SURFACE_TABLE, type SurfaceProps, type TrackSurfaceKind } from "../../src/lib/sim/track-surfaces";

const CASES = 160;
const QUERIES = 240;
const MANY = 60;
const BASE = 60;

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

const random = mulberry32(20261221 + 62);
const pick = <T>(list: readonly T[]): T => list[Math.floor(random() * list.length)];
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const count = (lo: number, hi: number) => lo + Math.floor(random() * (hi - lo + 1));

const ROAD = "Track_Collider_Road";
const NODE_NAMES = [
  ROAD, ROAD, ROAD, "Track_Surface_Road", "Track_Surface_Kerb", "Track_Surface_Grass", "Track_Surface_Runoff", "Track_Model",
  "", "", "Track Collider Road", "Track_Collider_Road.", "Track_Collider_Road_1", "Track_Collider_Wall_Left", "Track_Pitlane",
];
const CHILD_NAMES = ["", "", "a", ROAD, "Track_Surface_Kerb", "part", "node b"];
const MESH_NAMES = ["", "", "m", ROAD, "Track_Surface_Road", "Track_Surface_Kerb"];
const SCENE_NAMES = ["", "", "Scene", ROAD];
const SURFACE_EXTRAS: unknown[] = [
  { collider: "road", hidden: true },
  { collider: "road" },
  { surface: "road", grip: 1, hidden: true },
  { surface: "road", grip: 0.8 },
  { surface: "road" },
  { surface: "kerb", uvScaleM: 6, hidden: true },
  { surface: "kerb", uvScaleM: 2.5, maxRiseM: 0.05 },
  { surface: "kerb" },
  { surface: "kerb", uvScaleM: 0 },
  { surface: "kerb", uvScaleM: -3 },
  { surface: "kerb", uvScaleM: "4" },
  { surface: "sausage", maxRiseM: 0.12 },
  { surface: "sausage", maxRiseM: "0.1" },
  { surface: "runoff", grip: 0.5 },
  { surface: "runoff" },
  { surface: "grass", hidden: true },
  { surface: "grass", uvScaleM: 3 },
  { surface: "gravel" },
  { surface: "gravel", grip: 0.4, uvScaleM: 1.5 },
  { surface: "pitlane", overrideGround: true },
  { surface: "pitlane" },
  { surface: "road", fallbackGround: true },
  { surface: "road", overrideGround: "true" },
  { surface: "road", fallbackGround: 1 },
  { surface: "Road" },
  { surface: "mud" },
  { surface: 5 },
  { surface: "" },
  { surface: "kerb", collider: "wall" },
  { surface: "grass", collider: 0 },
  { surface: "grass", collider: "" },
  { surface: "runoff", collider: false },
  { surface: "road", collider: [] },
  { grip: "0.5", surface: "road" },
  { maxRiseM: 0.1 },
  { collider: "wall", hidden: true },
  { hidden: true },
  "text",
  7,
  [1, 2],
  null,
];

const KINDS: TrackSurfaceKind[] = ["road", "kerb", "sausage", "runoff", "pitlane", "grass", "gravel"];
const traitsOf = (p: SurfaceProps): number[] => [
  p.friction, p.wetFriction, p.rollingResistance, p.bumpHeightM, p.bumpLengthM, p.bumpRise, p.vibration, Number(p.validTrack), p.maxRiseM,
];
const hitOf = (found: boolean, h: GroundHit): (number | string)[] =>
  found ? [1, h.height, h.nx, h.ny, h.nz, KINDS.indexOf(h.surface), h.grip, ...traitsOf(h.props), h.source] : [0];

interface Shape {
  position: number[];
  uv: number[];
  triangles: number[];
}

/** A field of squares, gently uneven, over part of the circuit */
function field(): Shape {
  const columns = count(1, 8);
  const rows = count(1, 8);
  const size = between(1, 6);
  const x = between(-40, 20);
  const z = between(-40, 20);
  const y = pick([0, 0, 0.02, -0.03, between(-1, 3)]);
  const rough = pick([0, 0.01, 0.05, 0.3]);
  const out: Shape = { position: [], uv: [], triangles: [] };
  for (let r = 0; r <= rows; r++)
    for (let c = 0; c <= columns; c++) {
      out.position.push(x + c * size, y + between(-rough, rough), z + r * size);
      out.uv.push(c * between(0.2, 0.5), r / rows);
    }
  for (let r = 0; r < rows; r++)
    for (let c = 0; c < columns; c++) {
      const a = r * (columns + 1) + c;
      const b = a + 1;
      const d = a + columns + 1;
      const e = d + 1;
      if (chance(0.5)) out.triangles.push(a, d, e, a, e, b);
      else out.triangles.push(a, d, b, b, d, e);
    }
  return out;
}

/** Triangles anywhere: upright, flat, of no size */
function heap(): Shape {
  const out: Shape = { position: [], uv: [], triangles: [] };
  const vertices = count(3, 12);
  const x = between(-40, 30);
  const z = between(-40, 30);
  for (let v = 0; v < vertices; v++) {
    out.position.push(x + between(0, 12), between(-2, 4), z + between(0, 12));
    out.uv.push(between(-2, 2), between(-0.2, 1.2));
  }
  for (let t = count(1, 10) * 3; t > 0; t--) out.triangles.push(Math.floor(random() * vertices));
  return out;
}

/** A random place, turn and scale, or a matrix of any kind */
function placeNode(node: Record<string, unknown>): void {
  const position = new THREE.Vector3(between(-15, 15), between(-2, 2), between(-15, 15));
  const turn = new THREE.Quaternion(between(-0.3, 0.3), between(-1, 1), between(-0.3, 0.3), between(-1, 1)).normalize();
  const scale = new THREE.Vector3(pick([1, 1, 2, 0.5, -1]), pick([1, 1, 1.5]), pick([1, -1, 3, 0.8]));
  const how = random();
  if (how < 0.3) return;
  if (how < 0.65) {
    if (chance(0.7)) node.translation = position.toArray();
    if (chance(0.6)) node.rotation = turn.toArray();
    if (chance(0.3)) node.scale = scale.toArray();
    return;
  }
  const m = new THREE.Matrix4().compose(position, turn, scale);
  if (chance(0.3)) {
    // Sheared, or flattened to nothing
    const e = m.elements;
    if (chance(0.2)) e[0] = e[1] = e[2] = 0;
    else e[pick([1, 2, 4, 6, 8, 9])] += between(-0.4, 0.4);
  }
  node.matrix = Array.from(m.elements);
}

interface Built {
  glb: Buffer;
  fitted: boolean;
}

function makeModel(): Built {
  const json: Record<string, unknown> = { asset: { version: "2.0" } };
  const chunks: Buffer[] = [];
  let length = 0;
  const bufferViews: Record<string, unknown>[] = [];
  const accessors: Record<string, unknown>[] = [];
  const view = (bytes: Buffer) => {
    while (length % 4) {
      chunks.push(Buffer.alloc(1));
      length++;
    }
    bufferViews.push({ buffer: 0, byteOffset: length, byteLength: bytes.length });
    chunks.push(bytes);
    length += bytes.length;
    return bufferViews.length - 1;
  };
  const floats = (values: number[], type: string, minMax = false) => {
    const data = Buffer.from(new Float32Array(values).buffer);
    const per = type === "VEC3" ? 3 : 2;
    const accessor: Record<string, unknown> = { bufferView: view(data), componentType: 5126, count: values.length / per, type };
    if (minMax) {
      const f = Float32Array.from(values);
      const min = [Infinity, Infinity, Infinity];
      const max = [-Infinity, -Infinity, -Infinity];
      for (let i = 0; i < f.length; i++) {
        min[i % 3] = Math.min(min[i % 3], f[i]);
        max[i % 3] = Math.max(max[i % 3], f[i]);
      }
      Object.assign(accessor, { min, max });
    }
    accessors.push(accessor);
    return accessors.length - 1;
  };
  const indices = (values: number[]) => {
    accessors.push({ bufferView: view(Buffer.from(new Uint32Array(values).buffer)), componentType: 5125, count: values.length, type: "SCALAR" });
    return accessors.length - 1;
  };

  json.materials = [{ name: "plain" }];
  const meshes: Record<string, unknown>[] = [];
  for (let i = count(2, 7); i > 0; i--) {
    const primitives: Record<string, unknown>[] = [];
    for (let p = chance(0.7) ? 1 : count(2, 3); p > 0; p--) {
      const shape = chance(0.75) ? field() : heap();
      const normal = shape.position.map((_, k) => (k % 3 === 1 ? 1 : 0));
      const attributes: Record<string, number> = { POSITION: floats(shape.position, "VEC3", true), NORMAL: floats(normal, "VEC3") };
      if (chance(0.85)) attributes.TEXCOORD_0 = floats(shape.uv, "VEC2");
      const primitive: Record<string, unknown> = { attributes, material: 0 };
      if (chance(0.85)) primitive.indices = indices(shape.triangles);
      else {
        // Not indexed: the corners one after another
        const flat: Shape = { position: [], uv: [], triangles: [] };
        for (const t of shape.triangles) {
          flat.position.push(...shape.position.slice(3 * t, 3 * t + 3));
          flat.uv.push(...shape.uv.slice(2 * t, 2 * t + 2));
        }
        primitive.attributes = {
          POSITION: floats(flat.position, "VEC3", true),
          NORMAL: floats(flat.position.map((_, k) => (k % 3 === 1 ? 1 : 0)), "VEC3"),
          ...(chance(0.85) ? { TEXCOORD_0: floats(flat.uv, "VEC2") } : {}),
        };
      }
      primitives.push(primitive);
    }
    const mesh: Record<string, unknown> = { primitives };
    const name = pick(MESH_NAMES);
    if (name) mesh.name = name;
    if (chance(0.2)) mesh.extras = pick(SURFACE_EXTRAS);
    meshes.push(mesh);
  }
  json.meshes = meshes;

  const nodes: Record<string, unknown>[] = [];
  const makeNode = (name: string, depth: number): number => {
    const node: Record<string, unknown> = {};
    nodes.push(node);
    const index = nodes.length - 1;
    if (name) node.name = name;
    if (chance(0.8)) node.mesh = Math.floor(random() * meshes.length);
    if (name === ROAD && chance(0.8)) node.extras = { collider: "road", hidden: true };
    else if (chance(0.75)) node.extras = pick(SURFACE_EXTRAS);
    placeNode(node);
    if (depth < 3 && chance(0.4)) {
      const children: number[] = [];
      for (let c = count(1, 3); c > 0; c--) children.push(makeNode(pick(CHILD_NAMES), depth + 1));
      node.children = children;
    }
    return index;
  };
  const scenes: Record<string, unknown>[] = [];
  for (let s = chance(0.85) ? 1 : 2; s > 0; s--) {
    const roots: number[] = [];
    for (let r = count(1, 7); r > 0; r--) roots.push(makeNode(pick(NODE_NAMES), 0));
    // A node named twice in a scene, or a child that is also at the top
    if (chance(0.1)) roots.push(pick(roots));
    if (chance(0.1) && nodes.length > roots.length) roots.push(Math.floor(random() * nodes.length));
    const scene: Record<string, unknown> = { nodes: roots };
    const name = pick(SCENE_NAMES);
    if (name) scene.name = name;
    if (chance(0.08)) scene.extras = pick([{ surface: "grass" }, { surface: "road", collider: "road" }, "x"]);
    scenes.push(scene);
  }
  json.nodes = nodes;
  json.scenes = scenes;
  if (scenes.length > 1 || chance(0.5)) json.scene = Math.floor(random() * scenes.length);
  json.bufferViews = bufferViews;
  json.accessors = accessors;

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
  return { glb: Buffer.concat([header, chunk(0x4e4f534a, text), chunk(0x004e4942, bin)]), fitted: chance(0.5) };
}

/** FNV-1a over the float32 corners' bytes */
function hashOf(corners: Float32Array): number {
  const bytes = new Uint8Array(corners.buffer, corners.byteOffset, corners.byteLength);
  let h = 0x811c9dc5;
  for (const b of bytes) h = Math.imul(h ^ b, 0x01000193) >>> 0;
  return h;
}

async function run(built: Built) {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // No pictures in Node, and the ground needs none: the texture extensions are left out and every texture is a blank one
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
  const ab = built.glb.buffer.slice(built.glb.byteOffset, built.glb.byteOffset + built.glb.byteLength) as ArrayBuffer;
  const root = (await loader.parseAsync(ab, "")).scene;
  root.name = "CircuitTrack";
  root.updateMatrixWorld(true);
  // As trackColliders: no ground without a road collider
  if (!root.getObjectByName(ROAD)) return { ground: null };
  const ground = TrackColliderQuery.fromTrackRoot(root, DEFAULT_SURFACE_TABLE, { conformSurfaces: built.fitted, skipConformPass: true });
  const buffers = ground.toBuffers();
  const layers = buffers.layers.map((layer, i) => {
    const own: number[] = [];
    buffers.triLayer.forEach((l, t) => {
      if (l === i) own.push(t);
    });
    const corners = new Float32Array(own.length * 9);
    own.forEach((t, k) => corners.set(buffers.tris.subarray(t * 9, t * 9 + 9), k * 9));
    return {
      name: layer.name,
      road: layer.isRoadCollider,
      surface: layer.tagged ? layer.surface : null,
      triangles: own.length,
      corners: hashOf(corners),
    };
  });

  // The places asked about: over all the ground, from above it and from within it
  let lowX = Infinity, lowZ = Infinity, highX = -Infinity, highZ = -Infinity, lowY = Infinity, highY = -Infinity;
  for (let i = 0; i < buffers.tris.length; i += 3) {
    lowY = Math.min(lowY, buffers.tris[i + 1]);
    highY = Math.max(highY, buffers.tris[i + 1]);
    lowX = Math.min(lowX, buffers.tris[i]);
    highX = Math.max(highX, buffers.tris[i]);
    lowZ = Math.min(lowZ, buffers.tris[i + 2]);
    highZ = Math.max(highZ, buffers.tris[i + 2]);
  }
  if (!Number.isFinite(lowX)) lowX = lowZ = lowY = -1, highX = highZ = highY = 1;
  // Half the places on a triangle of the ground, the rest anywhere over it
  const triangles = buffers.tris.length / 9;
  let onX = 0;
  let onY = 0;
  let onZ = 0;
  const aim = () => {
    const t = Math.floor(random() * triangles) * 9;
    const a = random();
    const b = random() * (1 - a);
    onX = buffers.tris[t] + a * (buffers.tris[t + 3] - buffers.tris[t]) + b * (buffers.tris[t + 6] - buffers.tris[t]);
    onY = buffers.tris[t + 1] + a * (buffers.tris[t + 4] - buffers.tris[t + 1]) + b * (buffers.tris[t + 7] - buffers.tris[t + 1]);
    onZ = buffers.tris[t + 2] + a * (buffers.tris[t + 5] - buffers.tris[t + 2]) + b * (buffers.tris[t + 8] - buffers.tris[t + 2]);
  };
  let aimed = false;
  const x = () => {
    aimed = triangles > 0 && chance(0.5);
    if (aimed) aim();
    return aimed ? onX : between(lowX - 2, highX + 2);
  };
  const z = () => (aimed ? onZ : between(lowZ - 2, highZ + 2));
  // Over the ground aimed at, or within the whole ground's heights
  const from = () =>
    aimed ? onY + (chance(0.7) ? between(0.05, 3) : between(-1, 0.05)) : between(lowY - 2, highY + (chance(0.7) ? 12 : 0));
  const hits: unknown[] = [];
  for (let q = 0; q < QUERIES; q++) {
    const at = [x(), z(), from()];
    const hit = createGroundHit();
    hits.push({ at, hit: hitOf(ground.query(at[0], at[1], at[2], hit), hit) });
  }
  const many: unknown[] = [];
  for (let q = 0; q < MANY; q++) {
    const cx = x();
    const cz = z();
    const spread = chance(0.5) ? 0.3 : 4;
    const places = count(0, 8);
    const full = count(0, places);
    const xs: number[] = [];
    const zs: number[] = [];
    for (let k = 0; k < places; k++) {
      xs.push(cx + between(-spread, spread));
      zs.push(cz + between(-spread, spread));
    }
    const probe = from();
    const out = Array.from({ length: 8 }, createGroundHit);
    const found = ground.queryMany(xs, zs, places, probe, out, full);
    const answers: unknown[] = [found];
    for (let k = 0; k < places; k++) if ((found >> k) & 1) answers.push(k < full ? hitOf(true, out[k]) : out[k].height);
    many.push({ xs, zs, probe, full, answers });
  }
  const base: unknown[] = [];
  for (let q = 0; q < BASE; q++) {
    const at = [x(), z(), from()];
    const hit = createGroundHit();
    base.push({ at, hit: hitOf(ground.queryBase(at[0], at[1], at[2], hit), hit) });
  }
  return { ground: { layers, hits, many, base } };
}

async function main(): Promise<void> {
  if (process.env.MODEL) {
    const file = resolve(process.env.MODEL);
    const fitted = process.env.FITTED === "1";
    const result = await run({ glb: readFileSync(file), fitted });
    process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/ground-model-reference.ts", cases: [{ file, fitted, ...result }] })}\n`);
    return;
  }
  const cases = [];
  let grounds = 0;
  for (let c = 0; c < CASES; c++) {
    const built = makeModel();
    const result = await run(built);
    if (result.ground) grounds++;
    cases.push({ glb: built.glb.toString("base64"), fitted: built.fitted, ...result });
  }
  console.error(`${cases.length} models, ${grounds} with ground`);
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/ground-model-reference.ts", cases })}\n`);
}

const warn = console.warn;
console.warn = (...args: unknown[]) => {
  // Extras that aren't an object, which the models have on purpose
  if (typeof args[0] === "string" && args[0].includes("Ignoring primitive type .extras")) return;
  warn(...args);
};
void main();
