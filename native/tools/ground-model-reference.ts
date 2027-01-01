/**
 * The ground the web reads from a circuit's model (`TrackColliderQuery.fromTrackRoot`), for tests/circuit_ground_test.cpp.
 * The models are made up and written here, byte by byte, loaded by Three.js's GLTFLoader as the game loads a circuit,
 * and read by the web's own code. They have what the reading looks at: the road collider named once, twice, nested, by
 * its mesh's name alone, or missing; surface extras of every kind on nodes, meshes and the scene, good and bad; colliders
 * that name a surface; meshes of several parts, meshes shared by nodes; turned, mirrored and sheared nodes, as
 * translation, rotation and scale or as a matrix; two scenes. Half are laid out as a converted circuit: one or two
 * stretches of road with their collider, run-off, gravel, grass and kerbs, the second near enough that its bands lie over
 * the first's road. Half are read as fitted (`conformSurfaces`): the bands and collider fitted to the road and taken off
 * it where they lie on it, and the grass and kerbs then count otherwise. Of those, a third keep their bands as they are
 * (`scanRunoff`).
 *
 * For each model: its layers (name, road collider, surface named, triangles and a hash of their corners as the web keeps
 * them, in float32) and the ground under places all over it, by `query`, `queryMany` and `queryBase`.
 *
 * Until step 6.8 ends it is made with upstream's newer code, in a checkout of upstream's main with this folder and
 * `native/tests` copied into it.
 *
 * From the repository's root:
 *   npx tsx native/tools/ground-model-reference.ts > native/tests/circuit_ground_reference.json
 *
 * With LCTG=1 each ground also carries its collider as the game sends it to physics V4 (`encodeTrackCollider`, upstream's
 * newer code only), for `tools/v4-reference`'s `ground`.
 *
 * A circuit's own model instead, to check locally (`LCD_GROUND_REFERENCE=that.json` makes the test read it; never commit
 * one made of a mod): MODEL=path/to.glb FITTED=1 [SCAN_RUNOFF=1] npx tsx native/tools/ground-model-reference.ts > that.json
 */
import * as THREE from "three";
import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { createGroundHit, TrackColliderQuery, type GroundHit } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { DEFAULT_SURFACE_TABLE, type SurfaceProps, type TrackSurfaceKind } from "../../src/lib/sim/track-surfaces";

const CASES = 160;
const QUERIES = 150;
const MANY = 40;
const BASE = 40;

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
  // Lengths a 32-bit float doesn't hold, as physics V4 gets them
  { surface: "kerb", uvScaleM: 0.65 },
  { surface: "grass", uvScaleM: 2.37 },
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


/** A stretch of a converted circuit's lap: a curve, its road, collider and bands, as the porter lays them */
interface Strip {
  name: string;
  extras: unknown;
  shape: Shape;
}

function stretch(): Strip[] {
  const x0 = between(-30, 0);
  const z0 = between(-30, 0);
  const heading = between(0, 2 * Math.PI);
  const bend = between(-0.04, 0.04);
  const length = between(20, 45);
  const width = between(8, 12);
  const climb = pick([0, 0, between(-0.05, 0.05)]);
  const bank = pick([0, between(-0.04, 0.04), between(-0.04, 0.04), between(-0.9, 0.9)]);
  const base = pick([0, between(-2, 3)]);
  // Along the lap every `step` m: the centre, its heading
  const at = (d: number) => {
    const h = heading + bend * d;
    // (the curve's place, integrated roughly: good enough for made-up ground)
    const x = x0 + (Math.abs(bend) < 1e-9 ? d * Math.cos(heading) : (Math.sin(h) - Math.sin(heading)) / bend);
    const z = z0 + (Math.abs(bend) < 1e-9 ? d * Math.sin(heading) : (Math.cos(heading) - Math.cos(h)) / bend);
    return { x, z, y: base + climb * d, rx: -Math.sin(h), rz: Math.cos(h) };
  };
  /** A band from `near` to `far` m off the centre (negative: the other side), `across` columns */
  const band = (near: number, far: number, step: number, across: number, lift: () => number): Shape => {
    const out: Shape = { position: [], uv: [], triangles: [] };
    const rows = Math.max(1, Math.round(length / step));
    for (let r = 0; r <= rows; r++) {
      const c = at((r * length) / rows);
      for (let k = 0; k <= across; k++) {
        const off = near + ((far - near) * k) / across;
        out.position.push(c.x + c.rx * off, c.y + bank * off + lift(), c.z + c.rz * off);
        out.uv.push((r * length) / rows / 6, k / across);
      }
    }
    for (let r = 0; r < rows; r++)
      for (let k = 0; k < across; k++) {
        const a = r * (across + 1) + k;
        const b = a + 1;
        const d = a + across + 1;
        const e = d + 1;
        out.triangles.push(a, d, e, a, e, b);
      }
    return out;
  };
  const rough = pick([0, 0.01, 0.05, 0.15]);
  const bump = () => between(-rough, rough);
  const half = width / 2;
  const roadStep = pick([3, 4]);
  const margin = pick([1.6, 1.6, between(0.5, 2.6), between(1.9, 2.4)]);
  const strips: Strip[] = [
    { name: "Track_Surface_Road", extras: { surface: "road", grip: 1, hidden: true }, shape: band(-half, half, roadStep, 3, bump) },
    { name: "Track_Collider_Road", extras: { collider: "road", hidden: true }, shape: band(-half - margin, half + margin, 6, pick([2, 2, 4]), () => between(-0.05, 0.05)) },
  ];
  // The road's skirt down from an edge, at any slope: no ground to fit to when it is steep
  if (chance(0.4)) {
    const side = pick([-1, 1]);
    const drop = between(0.5, 3);
    // (often near the steepest a road's face may be to count: 0.5 up)
    const reach = drop * (chance(0.5) ? between(0.45, 0.62) : between(0.3, 2.5));
    const skirt = band(side * half, side * (half + reach), roadStep, 1, bump);
    for (let i = 0; i < skirt.position.length; i += 6) skirt.position[i + 4] -= drop;
    // In the road's own mesh, as the porter builds it (a node of another name isn't the road to the fitting)
    const road = strips[0].shape;
    const first = road.position.length / 3;
    road.position.push(...skirt.position);
    road.uv.push(...skirt.uv);
    road.triangles.push(...skirt.triangles.map((t) => t + first));
  }
  for (const side of [-1, 1]) {
    const runoff = between(0, 4);
    const gravel = chance(0.5) ? between(2, 6) : 0;
    const off = () => between(-0.3, 0.3) * pick([0, 0.1, 1]);
    if (runoff > 0.5) strips.push({ name: "Track_Surface_Runoff", extras: { surface: "runoff", hidden: true }, shape: band(side * half, side * (half + runoff), 3, 2, off) });
    if (gravel > 0) strips.push({ name: "Track_Surface_Gravel", extras: { surface: "gravel", hidden: true }, shape: band(side * (half + runoff), side * (half + runoff + gravel), 3, 2, off) });
    strips.push({ name: "Track_Surface_Grass", extras: { surface: "grass", hidden: true }, shape: chance(0.2) ? band(side * (half + runoff + gravel), side * (half + runoff + gravel + between(25, 45)), between(20, 40), 1, off) : band(side * (half + runoff + gravel), side * (half + runoff + gravel + between(6, 16)), 5, 2, off) });
    if (chance(0.6)) strips.push({ name: "Track_Surface_Kerb", extras: { surface: "kerb", uvScaleM: 6, hidden: true }, shape: band(side * (half - 0.3), side * (half + 0.9), 3, 2, () => between(0, 0.04)) });
  }
  return strips;
}

interface Built {
  glb: Buffer;
  fitted: boolean;
  /** Only the road collider is fitted */
  scanRunoff?: boolean;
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
  // Half are laid out as a converted circuit's lap, one or two stretches of it, the second crossing near the first;
  // their parts may also be gathered into one node of several parts, or nested
  const converted = chance(0.5);
  const strips = converted ? [...stretch(), ...(chance(0.7) ? stretch() : [])] : [];
  const stripMeshes: number[] = [];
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
  for (const strip of strips) {
    const normal = strip.shape.position.map((_, k) => (k % 3 === 1 ? 1 : 0));
    const attributes: Record<string, number> = { POSITION: floats(strip.shape.position, "VEC3", true), NORMAL: floats(normal, "VEC3") };
    if (chance(0.95)) attributes.TEXCOORD_0 = floats(strip.shape.uv, "VEC2");
    meshes.push({ name: strip.name, primitives: [{ attributes, indices: indices(strip.shape.triangles), material: 0 }] });
    stripMeshes.push(meshes.length - 1);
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
    if (strips.length && s === 1) {
      const holder: Record<string, unknown> | null = chance(0.2) ? { name: pick(["Track_Surfaces", "", "Track_Model"]), children: [] } : null;
      if (holder) {
        nodes.push(holder);
        roots.push(nodes.length - 1);
        if (chance(0.5)) placeNode(holder);
      }
      strips.forEach((strip, i) => {
        const node: Record<string, unknown> = { mesh: stripMeshes[i], extras: strip.extras };
        if (chance(0.97)) node.name = strip.name;
        if (chance(0.1)) placeNode(node);
        nodes.push(node);
        if (holder) (holder.children as number[]).push(nodes.length - 1);
        else roots.push(nodes.length - 1);
      });
      for (let r = count(0, 2); r > 0; r--) roots.push(makeNode(pick(NODE_NAMES), 0));
    } else for (let r = count(1, 7); r > 0; r--) roots.push(makeNode(pick(NODE_NAMES), 0));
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
  return { glb: Buffer.concat([header, chunk(0x4e4f534a, text), chunk(0x004e4942, bin)]), fitted: chance(converted ? 0.85 : 0.3) };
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
  const ground = TrackColliderQuery.fromTrackRoot(root, DEFAULT_SURFACE_TABLE, { conformSurfaces: built.fitted, scanRunoff: built.scanRunoff });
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
  if (process.env.LCTG !== "1") return { ground: { layers, hits, many, base } };
  const codec = "../../src/lib/sim/transport/track-codec";
  const { encodeTrackCollider } = (await import(codec)) as { encodeTrackCollider: (b: typeof buffers) => Uint8Array };
  return { ground: { layers, hits, many, base, lctg: Buffer.from(encodeTrackCollider(buffers)).toString("base64") } };
}

async function main(): Promise<void> {
  if (process.env.MODEL) {
    const file = resolve(process.env.MODEL);
    const fitted = process.env.FITTED === "1";
    const scanRunoff = process.env.SCAN_RUNOFF === "1";
    const result = await run({ glb: readFileSync(file), fitted, scanRunoff });
    process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/ground-model-reference.ts", cases: [{ file, fitted, scanRunoff, ...result }] })}\n`);
    return;
  }
  const cases = [];
  let grounds = 0;
  for (let c = 0; c < CASES; c++) {
    const built = makeModel();
    const scanRunoff = c % 3 === 1;
    const result = await run({ ...built, scanRunoff });
    if (result.ground) grounds++;
    cases.push({ glb: built.glb.toString("base64"), fitted: built.fitted, ...(scanRunoff ? { scanRunoff } : {}), ...result });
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
