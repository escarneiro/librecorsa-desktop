/**
 * The people the web puts in a circuit's stands and at its marshal posts (`placeCrowd` in `crowds.ts`,
 * `marshal-stations.ts`), whom of them it draws round the camera, and the figure they are, for `tests/crowd_test.cpp` and
 * `tests/crowd_look_test.cpp`. The circuits are made up: stands with steps, slopes, seats and seats' backs, roofs and
 * decks, crowds of their own, marshals and their posts, set beside the Test Pad's road, turned, mirrored and shared.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/crowd-reference.ts > native/tests/crowd_reference.json
 *
 * A circuit's own model instead, to check locally (`LCD_CROWD_REFERENCE=that.json` makes the test read it; never commit
 * one made of a mod): CIRCUIT=path/to/track_data.json MODEL=path/to.glb SEED=1 npx tsx native/tools/crowd-reference.ts
 */
import { buildSync } from "esbuild";
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";
import { resolve } from "node:path";
import type * as Three from "three";
import type { FlagPanelInput, FlagPanels } from "../../src/lib/render/flag-panels";
import type { Crowds, CrowdSurvey } from "../../src/lib/render/crowds";
import type { GroundHit, GroundQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { type BuiltTrackData, getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";

const require = createRequire(import.meta.url);
const THREE = require("three") as typeof Three;

interface Placement { count: number; place: Float32Array; look: Float32Array; col: Float32Array; keep: Float32Array }
interface FlagModule {
  createFlagPanels(root: Three.Object3D, track: BuiltTrackData, ground: GroundQuery | null): FlagPanels | null;
}
interface CrowdModule {
  placeCrowd(root: Three.Object3D, track: BuiltTrackData, ground: GroundQuery | null, seed: number): {
    placement: Placement; proxies: Three.Mesh[]; survey: CrowdSurvey;
  };
  createCrowds(root: Three.Object3D, track: BuiltTrackData, ground: GroundQuery | null, seed: number): Crowds | null;
  buildFigureGeometry(): Three.BufferGeometry;
}
/** The web's file with what it keeps to itself given out too */
const bundled = <T,>(name: string, more = ""): T => {
  const file = `src/lib/render/${name}.ts`;
  const built = buildSync({
    stdin: { contents: `${readFileSync(file, "utf8")}\n${more}\n`, resolveDir: resolve("src/lib/render"), sourcefile: `${name}.ts`, loader: "ts" },
    bundle: true, write: false, format: "cjs", platform: "node", external: ["three", "three/*"], tsconfig: "tsconfig.json", logLevel: "error",
  });
  const module = { exports: {} as T };
  new Function("require", "module", "exports", built.outputFiles[0].text)(require, module, module.exports);
  return module.exports;
};
const web = bundled<CrowdModule>("crowds", "export { placeCrowd };");
const webFlags = bundled<FlagModule>("flag-panels");

let a = 20261225;
function random(): number {
  a = (a + 0x6d2b79f5) >>> 0;
  let t = a;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const count = (lo: number, hi: number) => lo + Math.floor(random() * (hi - lo + 1));
const oneOf = <T>(list: readonly T[]) => list[Math.floor(random() * list.length)];

/** As `Fingerprint` in tests/fingerprint.hpp */
class Hash {
  private a = 0x811c9dc5;
  private b = 0x1234567;
  private view = new DataView(new ArrayBuffer(8));
  add(y: number) {
    this.view.setFloat64(0, y);
    for (const word of Number.isNaN(y) ? [0x7ff80000, 0] : [this.view.getUint32(0), this.view.getUint32(4)]) {
      this.a = Math.imul(this.a ^ word, 0x01000193);
      this.a ^= this.a >>> 15;
      this.b = Math.imul(this.b ^ word, 0x5bd1e995);
      this.b ^= this.b >>> 13;
    }
  }
  get pair() { return [this.a >>> 0, this.b >>> 0]; }
}
const hashOf = (values: ArrayLike<number>, n = values.length) => {
  const hash = new Hash();
  for (let i = 0; i < n; i++) hash.add(values[i]);
  return hash.pair;
};

function courseOf(file: string, id: string): BuiltTrackData {
  setActiveTrack(id, JSON.parse(readFileSync(file, "utf8")) as RawTrackJson);
  return getActiveTrackData();
}

/** Uneven ground with some road on it and some holes: as `MadeGround` in tests/crowd_test.cpp */
const madeGround = {
  query(x: number, z: number, from: number, out: GroundHit): boolean {
    const height = x * 0.01 - z * 0.005;
    if (height > from || Math.floor(x / 40) % 5 === 0) return false;
    out.height = height;
    out.surface = Math.floor(z / 30) % 4 === 0 ? "road" : "grass";
    out.source = "made";
    return true;
  },
} as unknown as GroundQuery;

// ---- Made-up circuits

type Triangles = number[][];
const quad = (p: number[], q: number[], r: number[], s: number[]): Triangles => [[...p, ...q, ...r], [...p, ...r, ...s]];
/** Facing up, sloping down towards +z by `drop` over `deep` */
const slab = (x: number, y: number, z: number, wide: number, deep: number, drop = 0): Triangles =>
  quad([x, y, z], [x, y - drop, z + deep], [x + wide, y - drop, z + deep], [x + wide, y, z]);
const upright = (x: number, y: number, z: number, wide: number, tall: number): Triangles =>
  quad([x, y, z], [x + wide, y, z], [x + wide, y + tall, z], [x, y + tall, z]);
const SHAPES: Record<string, () => Triangles> = {
  slope: () => {
    const [wide, deep, rows] = [between(4, 40), between(3, 15), count(1, 3)];
    const drop = deep * oneOf([0.1, 0.25, 0.31, 0.5, 0.7, 0.78, 1.1]);
    return Array.from({ length: rows }, (_, i) => slab(i * wide, 8, 0, wide, deep, drop)).flat();
  },
  steps: () => Array.from({ length: count(3, 14) }, (_, i) => [...slab(0, i * 0.42, -i * 0.8, 20, oneOf([0.35, 0.8, 1.5, 1.7])), ...upright(0, i * 0.42, -i * 0.8, 20, 0.42)]).flat(),
  pans: () => Array.from({ length: count(5, 80) }, (_, i) => slab((i % 12) * 0.55, Math.floor(i / 12) * 0.4, -Math.floor(i / 12) * 0.8, 0.45, 0.4)).flat(),
  backs: () => Array.from({ length: count(5, 80) }, (_, i) => upright((i % 12) * 0.55, Math.floor(i / 12) * 0.4, -Math.floor(i / 12) * 0.8, 0.45, 0.42)).flat(),
  deck: () => slab(0, oneOf([0, 6, 60]), 0, between(8, 40), between(4, 20)),
  small: () => slab(0, 1, 0, between(0.1, 1.2), between(0.1, 1.2)),
  cards: () => Array.from({ length: count(1, 12) }, (_, i) => upright(i * 7, 0, -i, between(2, 7), between(1, 3))).flat(),
  box: () => {
    const [w, h, d] = [between(0.6, 3), between(1, 3), between(0.6, 3)];
    return [...upright(0, 0, d, w, h), ...slab(0, h, 0, w, d), ...quad([w, 0, 0], [0, 0, 0], [0, h, 0], [w, h, 0])];
  },
  heap: () => Array.from({ length: count(1, 30) }, () => Array.from({ length: 9 }, () => between(-6, 6))),
  many: () => Array.from({ length: 12 }, (_, i) => [i, 0, 0, i + 0.3, 0, 0, i, 0.4, 0]),
  // Enough for more than a circuit may have
  hillside: () => slab(-130, 60, 0, 260, 130, 60),
  wall: () => upright(0, 0, 0, 150, 100),
  row: () => Array.from({ length: 100 }, (_, i) => [(i % 10) * 14, 0, Math.floor(i / 10) * 14, (i % 10) * 14 + 0.3, 0, Math.floor(i / 10) * 14, (i % 10) * 14, 0.4, Math.floor(i / 10) * 14]),
  // Level ones round the size where a deck begins, and with their longest side in each place
  decks: () => Array.from({ length: 24 }, (_, i) => {
    const [long, deep, x] = [between(1.6, 4.5), between(1.2, 2.2), i * 6];
    const corners = [[x, 1, 0], [x + long / 2, 1, deep], [x + long, 1, 0]];
    return [0, 1, 2].flatMap((k) => corners[(k + i) % 3]);
  }),
  slivers: () => Array.from({ length: 30 }, (_, i) => [i, 1, 0, i, 1, between(0.02, 0.06), i + between(0.02, 0.06), 1, 0]),
  // As many as marshals need, and no more
  marshals: () => Array.from({ length: 12 }, (_, i) => [i, 0, 0, i + 0.3, 0, 0, i, 0.4, 0]),
  // Fewer triangles than a crowd's, with an area round one's
  fence: () => upright(0, 0, 0, between(42, 56), 3),
  nothing: () => [[1, 1, 1, 1, 1, 1, 1, 1, 1]],
};
const NAMES: [string[], string[]][] = [
  [["gstand", "Main-GSTAND", "Grandstand_01", "tribuna", "Bleachers", "woodstand_a", "stairs", "pstand2", "StandA", "standb"], ["slope", "steps", "steps", "deck", "pans", "small", "heap"]],
  [["seats", "seat_material", "Plastic Seat", "SEATS_red"], ["backs", "backs", "pans", "steps", "heap", "slope"]],
  [["Stand_Crowd", "stand_crowd", "Stand_Crowd2"], ["cards", "pans", "steps"]],
  [["crowd_01", "People", "3d_people", "3dpeople2", "peoplesit", "Spectators", "PUBLICO"], ["cards", "cards", "many", "small", "heap"]],
  [["marshal", "Marshalls", "marshal2", "dmarshal_a", "marsh_or1", "marsh_p2", "worker", "Workers", "marshall_x"], ["many", "small", "box"]],
  [["marshal post", "marshal_hut", "MarshalPost2", "marshbox", "marshh", "marsh stand", "marshalhutt", "v12b_marshal", "v3b_marshal shed", "marshalorange"], ["box", "box", "heap"]],
  [["gstand_roof", "seat frame", "grandstand canopy", "stand", "standC", "a standa", "seat_fence", "stair_rail", "asphalt", "", "trees", "marshal post crowd", "marshh2", "coworker"], ["slope", "steps", "deck", "box", "backs"]],
];

interface Made { json: Record<string, unknown>; bytes: Buffer; root: Three.Group }

/** The circuit as a GLB, for the port, and as Three.js's objects */
async function made(track: BuiltTrackData, wanted: number[], shape?: string, called?: string, apart?: number): Promise<Made> {
  const chunks: Buffer[] = [];
  let length = 0;
  const bufferViews: unknown[] = [];
  const accessors: unknown[] = [];
  const add = (bytes: Buffer, accessor: Record<string, unknown>) => {
    bufferViews.push({ buffer: 0, byteOffset: length, byteLength: bytes.length });
    chunks.push(bytes);
    length += bytes.length;
    accessors.push({ bufferView: bufferViews.length - 1, ...accessor });
    return accessors.length - 1;
  };
  const materials: unknown[] = [];
  const primitives = (kind: number) => {
    const [names, shapes] = NAMES[kind];
    const drawn = shape ?? oneOf(shapes);
    const triangles = SHAPES[drawn]();
    if (chance(0.1)) triangles.push(...SHAPES.nothing());
    const position = Float32Array.from(triangles.flat());
    const min = [0, 1, 2].map((axis) => Math.min(...position.filter((_, i) => i % 3 === axis)));
    const max = [0, 1, 2].map((axis) => Math.max(...position.filter((_, i) => i % 3 === axis)));
    const POSITION = add(Buffer.from(position.buffer), { componentType: 5126, count: position.length / 3, type: "VEC3", min, max });
    // Many are the same few drawn again and again
    const corners = (position.length / 3) * (drawn === "many" ? count(20, 130) : drawn === "marshals" ? 26 : 1);
    const indices = add(Buffer.from(Uint32Array.from({ length: corners }, (_, i) => i % (position.length / 3)).buffer), { componentType: 5125, count: corners, type: "SCALAR" });
    // Nobody looks at the normals, but the port wants some
    const out: Record<string, unknown> = { attributes: { POSITION, NORMAL: POSITION }, indices };
    if (called !== undefined || chance(0.97)) {
      const name = called ?? oneOf(names);
      materials.push(name || chance(0.5) ? { name } : {});
      out.material = materials.length - 1;
    }
    return out;
  };
  const meshes: unknown[] = [];
  const nodes: Record<string, unknown>[] = [];
  const top: number[] = [];
  const half = track.totalLengthM;
  for (const kind of wanted) {
    const parts = called === undefined && chance(0.15) ? count(2, 3) : 1;
    meshes.push({ primitives: Array.from({ length: parts }, (_, i) => primitives(i === 0 ? kind : count(0, NAMES.length - 1))) });
    for (let copies = chance(0.2) ? count(2, 4) : 1; copies > 0; copies--) {
      // Beside the road, mostly facing it; now and then on it, over it or far from it
      const sample = track.getSampleAtDistance(between(0, half));
      const side = oneOf([-1, 1]);
      const away = apart ?? sample.width / 2 + (chance(0.8) ? between(4, 60) : chance(0.5) ? between(-8, 4) : between(250, 420));
      const x = sample.position.x + sample.binormal.x * away * side;
      const z = sample.position.z + sample.binormal.z * away * side;
      const yaw = Math.atan2(sample.position.x - x, sample.position.z - z) + (chance(0.8) ? between(-0.3, 0.3) : between(-3, 3));
      const node: Record<string, unknown> = {
        name: `n${nodes.length}`, mesh: meshes.length - 1,
        translation: [x, sample.position.y + (chance(0.9) ? between(-1, 3) : 40), z], rotation: [0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2)],
      };
      if (chance(0.25)) node.scale = oneOf([[-1, 1, 1], [1, 1, -1], [1.2, 0.9, 1], [-1, 1, -1]]);
      nodes.push(node);
      const index = nodes.length - 1;
      if (chance(0.2)) {
        nodes.push({ name: `g${nodes.length}`, children: [index], translation: [0, 0.25, 0], ...(chance(0.3) ? { scale: [-1, 1, 1] } : {}) });
        // Turned about the world's middle, it would land elsewhere: only moved or mirrored
        top.push(nodes.length - 1);
      } else top.push(index);
    }
  }
  const bytes = Buffer.concat(chunks);
  const json = { asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: top }], nodes, meshes, materials, accessors, bufferViews, buffers: [{ byteLength: bytes.length }] };
  return { json, bytes, root: await loaded(glbOf(json, bytes)) };
}

function glbOf(json: unknown, bytes: Buffer): Buffer {
  let text = Buffer.from(JSON.stringify(json));
  text = Buffer.concat([text, Buffer.alloc((4 - (text.length % 4)) % 4, " ")]);
  const head = Buffer.alloc(20);
  head.write("glTF", 0);
  head.writeUInt32LE(2, 4);
  head.writeUInt32LE(28 + text.length + bytes.length, 8);
  head.writeUInt32LE(text.length, 12);
  head.write("JSON", 16);
  const mid = Buffer.alloc(8);
  mid.writeUInt32LE(bytes.length, 0);
  mid.write("BIN\0", 4);
  return Buffer.concat([head, text, mid, bytes]);
}

const { GLTFLoader } = require("three/examples/jsm/loaders/GLTFLoader.js") as typeof import("three/examples/jsm/loaders/GLTFLoader.js");
const { MeshoptDecoder } = require("three/examples/jsm/libs/meshopt_decoder.module.js") as typeof import("three/examples/jsm/libs/meshopt_decoder.module.js");
async function loaded(glb: Buffer): Promise<Three.Group> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // No pictures in Node, and none are needed: every texture is a blank one
  const all = loader as unknown as { pluginCallbacks: ((parser: unknown) => { name?: string })[] };
  all.pluginCallbacks = all.pluginCallbacks.filter((plugin) => {
    try {
      return !/texture/i.test(plugin({ json: {}, options: {} }).name ?? "");
    } catch {
      return true;
    }
  });
  loader.register((parser) => {
    (parser as unknown as { loadTexture: () => Promise<Three.Texture> }).loadTexture = () => Promise.resolve(new THREE.Texture());
    return { name: "no-pictures" } as never;
  });
  const buffer = glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer;
  const root = (await loader.parseAsync(buffer, "")).scene as Three.Group;
  root.name = "CircuitTrack";
  return root;
}

/** Where the flags are shown: the panels' places and turns, or the corners of the circuit's own lights */
function flagPostsOf(root: Three.Object3D, track: BuiltTrackData, ground: GroundQuery | null) {
  const panels = webFlags.createFlagPanels(root, track, ground);
  if (!panels) return { own: false, count: 0, hash: hashOf([]), some: [] };
  const mesh = panels.group.children.at(-1) as Three.InstancedMesh;
  const values = panels.survey.ownLights
    ? Array.from(mesh.geometry.getAttribute("position").array)
    : Array.from({ length: mesh.count }, (_, i) => [12, 13, 14, 0, 8].map((k) => mesh.instanceMatrix.array[i * 16 + k])).flat();
  const out = { own: panels.survey.ownLights, count: panels.survey.stations, hash: hashOf(values), some: values.slice(0, 10) };
  panels.dispose();
  return out;
}

/** Cars about a lap, now and then in trouble, and what each post's light shows: 0 dark, 1 green, 2 yellow, 3 blue */
function flagDrivesOf(root: Three.Object3D, track: BuiltTrackData, frames: number) {
  const panels = webFlags.createFlagPanels(root, track, madeGround)!;
  const mesh = panels.group.children.at(-1) as Three.InstancedMesh;
  const colours = () => (panels.survey.ownLights ? mesh.geometry.getAttribute("color") : mesh.instanceColor!).array;
  const cars = Array.from({ length: 5 }, (_, i) => ({ id: String(i), s: between(0, track.totalLengthM), speed: 40, side: 0, backwards: false, racing: true, left: 0 }));
  let now = between(0, 100);
  let [racing, vsc, blue] = [false, false, false];
  const out = [];
  for (let f = 0; f < frames; f++) {
    const dt = oneOf([0.016, 0.05, 0.05, 0.11, 0.2, 0.3]);
    now += dt;
    if (f === 10) racing = true;
    if (f > 10 && chance(0.002)) racing = !racing;
    if (chance(0.01)) vsc = !vsc && chance(0.4);
    if (chance(0.03)) blue = !blue;
    const poses = cars.map((c) => {
      c.left -= dt;
      if (c.left < 0) {
        const trouble = chance(0.45);
        c.left = trouble ? between(0.1, 4) : between(2, 12);
        c.speed = trouble ? oneOf([0, 1.9, 2.1, 5, 8.9, 9.1, 40]) : 40;
        c.backwards = trouble && chance(0.3);
        c.side = trouble && chance(0.5) ? oneOf([-1, 1]) * oneOf([0.5, 0.9, 1.1, 4, 7.9, 8.1]) : 0;
        if (chance(0.02)) c.racing = !c.racing;
      }
      c.s = (c.s + (c.backwards ? -1 : 1) * c.speed * dt + track.totalLengthM) % track.totalLengthM;
      const at = track.getSampleAtDistance(c.s);
      const away = c.side === 0 ? 0 : Math.sign(c.side) * (at.width / 2 + Math.abs(c.side));
      const along = (c.backwards ? -1 : 1) * c.speed;
      // Its place along the lap is only about right
      return { id: c.id, x: at.position.x + at.binormal.x * away, z: at.position.z + at.binormal.z * away, s: c.s + between(-3, 3), speedMs: Math.hypot(at.tangent.x * along, at.tangent.z * along), vx: at.tangent.x * along, vz: at.tangent.z * along, racing: c.racing, hazard: false };
    });
    const input: FlagPanelInput = { racing, vsc, blue, playerS: poses[0].s, cars: poses };
    panels.update(dt, now, input);
    const lit = colours();
    const shown = Array.from({ length: lit.length / 3 }, (_, i) => (lit[i * 3 + 2] > 1 ? 3 : lit[i * 3] > 1 ? 2 : lit[i * 3 + 1] > 1 ? 1 : 0)).join("");
    out.push({ dt, now, on: [racing, vsc, blue].map(Number), s: input.playerS, cars: poses.map((p) => [Number(p.id), p.x, p.z, p.s, p.vx, p.vz, Number(p.racing)]), shown });
  }
  panels.dispose();
  return out;
}

function peopleOf(root: Three.Object3D, track: BuiltTrackData, ground: GroundQuery | null, seed: number) {
  const { placement: p, proxies, survey } = web.placeCrowd(root, track, ground, seed);
  return {
    flagPosts: flagPostsOf(root, track, ground),
    seed, ground: ground !== null, count: p.count, hashes: [p.place, p.look, p.col, p.keep].map((values) => hashOf(values)),
    // To see where they part
    some: [0, Math.floor(p.count / 2), p.count - 1].filter((i) => i >= 0 && p.count > 0).map((i) => [i, ...p.place.slice(i * 4, i * 4 + 4), ...p.look.slice(i * 4, i * 4 + 4), ...p.col.slice(i * 4, i * 4 + 4), p.keep[i]]),
    standIns: proxies.map((mesh) => mesh.name),
    survey: { seats: survey.seats, marshals: survey.marshals, flashes: survey.flashPoints, ownCrowd: survey.ownCrowd, ownMarshals: survey.ownMarshals, posts: survey.posts },
  };
}

/** Flights over a circuit: whom each frame draws */
function flightsOf(root: Three.Object3D, track: BuiltTrackData, seed: number) {
  const { placement } = web.placeCrowd(root, track, madeGround, seed);
  const people = Array.from({ length: placement.count }, (_, i) => [placement.place[i * 4], placement.place[i * 4 + 2]]);
  const flights = [];
  for (const [tier, flashes] of [["high", false], ["medium", false], ["high", true], ["medium", true]] as const) {
    (globalThis as { window?: unknown }).window = { location: { search: flashes ? "?crowd-flashes=on" : "" } };
    const crowd = web.createCrowds(root, track, madeGround, seed)!;
    const mesh = crowd.mesh;
    const attribute = (name: string) => mesh.geometry.getAttribute(name).array as Float32Array;
    const camera = new THREE.PerspectiveCamera();
    const frames = [];
    let now = between(0, 5000);
    let at = 0;
    // From where someone is
    const someone = oneOf(people);
    let s = track.projectWorldToTrack(someone[0], someone[1]).s;
    let height = 2;
    let yaw = 0;
    let night = 0;
    crowd.setTier(tier);
    for (let i = 0; i < 60; i++) {
      now += oneOf([8, 16, 16, 40, 245, 251, 120]);
      s += oneOf([0, 0.5, 1, 3, 9.5, 11, -8, -9.5]);
      if (chance(0.05)) s += 900;
      if (chance(0.1)) height = oneOf([1.2, 2, 30, 150]);
      if (chance(0.2)) yaw += between(-1, 1);
      if (flashes && chance(0.15)) night = oneOf([0, 0.3, 0.41, 0.7, 1]);
      const sample = track.getSampleAtDistance(s);
      camera.position.set(sample.position.x, sample.position.y + height, sample.position.z);
      camera.rotation.set(oneOf([0, 0, -0.2]), yaw, 0, "YXZ");
      camera.updateMatrixWorld(true);
      const forward = camera.getWorldDirection(new THREE.Vector3());
      crowd.update(now, camera, [camera.position], night);
      const n = (mesh.geometry as Three.InstancedBufferGeometry).instanceCount;
      at += n;
      const hash = new Hash();
      for (const name of ["aPlace", "aLook", "aCol"]) { const values = attribute(name); for (let k = 0; k < n * 4; k++) hash.add(values[k]); }
      frames.push({ now, eye: camera.position.toArray(), forward: forward.toArray(), flashes: (mesh.userData.crowdUniforms as { uCrowdNight: { value: number } }).uCrowdNight.value > 0, count: n, hash: hash.pair });
    }
    if (at === 0) process.stderr.write("a flight without people\n");
    flights.push({ tier, frames });
    crowd.dispose();
  }
  return flights;
}

async function main(): Promise<void> {
  if (process.env.MODEL) {
    const track = courseOf(process.env.CIRCUIT!, "own");
    const root = await loaded(readFileSync(process.env.MODEL));
    // The port keeps positions in 32 bits, also where the file has them as fractions in 16: a hair's breadth, but chance may
    // then fall otherwise
    const done = new Set<unknown>();
    root.traverse((o) => {
      const g = (o as Three.Mesh).geometry;
      if (!g || done.has(g)) return;
      done.add(g);
      const p = g.getAttribute("position");
      g.setAttribute("position", new THREE.BufferAttribute(Float32Array.from({ length: p.count * 3 }, (_, i) => p.getComponent(Math.floor(i / 3), i % 3)), 3));
    });
    process.stdout.write(JSON.stringify({ own: { circuit: resolve(process.env.CIRCUIT!), model: resolve(process.env.MODEL), ...peopleOf(root, track, null, Number(process.env.SEED ?? 1)) } }));
    return;
  }
  const pad = courseOf("test-content/tracks/test_pad/track_data.json", "test_pad");
  const circuits = [];
  // First each kind of thing alone, and then all sorts of them together
  const lists = [...Array.from({ length: 28 }, (_, i) => Array.from({ length: count(1, 4) }, () => i % NAMES.length)), ...Array.from({ length: 40 }, () => Array.from({ length: count(1, 8) }, () => count(0, NAMES.length - 1))), []];
  for (const [i, list] of lists.entries()) {
    const { json, bytes, root } = await made(pad, list);
    circuits.push({ glb: glbOf(json, bytes).toString("base64"), ...peopleOf(root, pad, i % 3 ? madeGround : null, 1 + Math.floor(random() * 4e9)) });
  }
  for (const [kinds, shape] of [[Array(5).fill(0), "hillside"], [Array(6).fill(0).concat(3), "hillside"], [[3, 3], "wall"], [[5, 5], "row"]] as [number[], string][]) {
    const { json, bytes, root } = await made(pad, kinds, shape);
    circuits.push({ glb: glbOf(json, bytes).toString("base64"), ...peopleOf(root, pad, madeGround, 1 + Math.floor(random() * 4e9)) });
  }
  // Each name by itself, on what shows whether it is taken
  for (const [kind, [names]] of NAMES.entries())
    for (const name of names) {
      const { json, bytes, root } = await made(pad, [kind], ["steps", "backs", "cards", "marshals", "marshals", "box", "marshals"][kind], name, 30);
      circuits.push({ glb: glbOf(json, bytes).toString("base64"), ...peopleOf(root, pad, madeGround, 1 + Math.floor(random() * 4e9)) });
    }
  for (const [kind, shape, name, apart, times] of [[0, "decks", "gstand", 30, 3], [0, "slivers", "gstand", 30, 2], [3, "fence", "crowd", 30, 6], [5, "box", "marshbox", 113, 2], [5, "box", "marshbox", 118, 2], [5, "box", "marshbox", 124, 2]] as [number, string, string, number, number][])
    for (let i = 0; i < times; i++) {
      const { json, bytes, root } = await made(pad, [kind], shape, name, apart);
      circuits.push({ glb: glbOf(json, bytes).toString("base64"), ...peopleOf(root, pad, madeGround, 1 + Math.floor(random() * 4e9)) });
    }
  // Lights of the circuit's own, some too far to be its
  for (const [name, apart] of [["yellowflagmonitor_lites", 20], ["FIAdigiFLAG", 8], ["lg_marshal_light_a", 60], ["fiadigiflag", 119], ["fiadigiflag", 121], ["fiadigiflag2", 20]] as [string, number][]) {
    const { json, bytes, root } = await made(pad, [5, 5, 5], "box", name, apart);
    circuits.push({ glb: glbOf(json, bytes).toString("base64"), ...peopleOf(root, pad, madeGround, 1 + Math.floor(random() * 4e9)) });
  }
  // A long lap up and down hills, its two walls not as far
  const hills = courseOf("native/tests/hilly_track.json", "hilly");
  for (const list of [[], [0, 1], [5, 0], [1, 2, 3], [0, 1, 2, 3, 4, 5]]) {
    const { json, bytes, root } = await made(hills, list);
    circuits.push({ hills: true, glb: glbOf(json, bytes).toString("base64"), ...peopleOf(root, hills, madeGround, 1 + Math.floor(random() * 4e9)) });
  }
  // One with more seats than are drawn, one with a crowd of its own, and marshals
  const big = async (kinds: number[], shape?: string) => {
    const { json, bytes, root } = await made(pad, kinds, shape);
    const seed = Math.floor(random() * 4e9);
    return { glb: glbOf(json, bytes).toString("base64"), seed, flights: flightsOf(root, pad, seed) };
  };
  const picked = [await big(Array(4).fill(0), "hillside"), await big([...Array(8).fill(0), ...Array(6).fill(3), 5, 5, 5])];
  const flagged = [];
  for (const [hilly, kinds, name] of [[true, [], undefined], [false, [], undefined], [false, [5, 5, 5, 5, 5], "marshal post"], [false, [5, 5, 5], "fiadigiflag"]] as [boolean, number[], string | undefined][]) {
    const track = hilly ? courseOf("native/tests/hilly_track.json", "hilly") : courseOf("test-content/tracks/test_pad/track_data.json", "test_pad");
    const { json, bytes, root } = await made(track, kinds, "box", name, 20);
    flagged.push({ hills: hilly, glb: glbOf(json, bytes).toString("base64"), frames: flagDrivesOf(root, track, 700) });
  }
  const g = web.buildFigureGeometry();
  const figure = Object.fromEntries([...["position", "normal", "aRig"].map((name) => [name, Array.from(g.getAttribute(name).array)]), ["indices", Array.from(g.index!.array)]]);
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/crowd-reference.ts", circuits, picked, flagged, figure })}\n`);
}
void main();
