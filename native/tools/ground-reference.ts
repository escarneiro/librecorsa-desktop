/**
 * What the web version's ground and barriers give, for `tests/ground_test.cpp` to compare `sim/` with. The circuits'
 * surfaces and barriers are made up, the same here and there: there is no real one with a model in the repository. The
 * ground from a circuit's samples is that of the Test Pad and of `tests/hilly_track.json`. From the repository's root:
 *
 *   npx tsx native/tools/ground-reference.ts > native/tests/ground_reference.inc
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { TrackSampleGroundQuery } from "../../src/lib/sim/f12026-car/F12026CarSim";
import {
  convexHullIndices, createGroundHit, createWallEndHit, createWallHit, OUTLINE_EDGE_STRIDE, TrackColliderQuery, TrackWallQuery, wallCornerContact,
  wallEndInOutline, wallSweep, writeOutlineEdges, type GroundHit,
} from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import {
  DEFAULT_SURFACE_TABLE, kerbProfileM, resolveSurfaceTable, surfaceDragN, surfaceRippleM, type SurfaceProps, type SurfaceTable, type SurfaceTableOverrides,
  type TrackSurfaceKind,
} from "../../src/lib/sim/track-surfaces";
import { getActiveSurfaceTable, getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";
import { around, printFingerprints, within } from "./fingerprint";

const COUNT = 100_000;
/** Questions asked of each made-up circuit */
const ASKED = 500;

const KINDS: TrackSurfaceKind[] = ["road", "kerb", "sausage", "runoff", "pitlane", "grass", "gravel"];
const chance = (share: number): boolean => within(0, 1) < share;
const count = (low: number, high: number): number => Math.floor(within(low, high + 1));

const traitsOf = (p: SurfaceProps): number[] => [
  p.friction, p.wetFriction, p.rollingResistance, p.bumpHeightM, p.bumpLengthM, p.bumpRise, p.vibration, Number(p.validTrack), p.maxRiseM,
];
const hitOf = (found: boolean, h: GroundHit, layer: number): number[] =>
  found ? [1, h.height, h.nx, h.ny, h.nz, KINDS.indexOf(h.surface), h.grip, ...traitsOf(h.props), layer] : [0];

// ---- Surfaces of made-up circuits

interface Shape {
  corners: number[];
  texture: number[];
}

/** Squares of two triangles each, bumpy by `rough` */
function field(x: number, y: number, z: number, columns: number, rows: number, size: number, rough: number): Shape {
  const heights = Array.from({ length: (columns + 1) * (rows + 1) }, () => y + within(-rough, rough));
  const out: Shape = { corners: [], texture: [] };
  for (let r = 0; r < rows; r++) {
    for (let c = 0; c < columns; c++) {
      for (const [dc, dr] of [[0, 0], [0, 1], [1, 1], [0, 0], [1, 1], [1, 0]]) {
        out.corners.push(x + (c + dc) * size, heights[(r + dr) * (columns + 1) + c + dc], z + (r + dr) * size);
        out.texture.push((c + dc) * 0.37, (r + dr) / rows);
      }
    }
  }
  return out;
}

/** Triangles anywhere: upright, lying on one another, or of no size */
function heap(x: number, y: number, z: number, triangles: number, size: number, rough: number): Shape {
  const out: Shape = { corners: [], texture: [] };
  for (let i = 0; i < triangles; i++) {
    const thin = chance(0.1);
    for (let k = 0; k < 3; k++) {
      out.corners.push(thin && k === 2 ? out.corners[9 * i] : x + within(0, size));
      out.corners.push(y + within(-rough, rough));
      out.corners.push(thin && k === 2 ? out.corners[9 * i + 2] : z + within(0, size));
      out.texture.push(within(-3, 3), within(-0.2, 1.2));
    }
  }
  return out;
}

/** One on another, each covering nearly the same ground */
function pile(x: number, y: number, z: number, triangles: number, size: number): Shape {
  const out: Shape = { corners: [], texture: [] };
  for (let i = 0; i < triangles; i++) {
    for (let k = 0; k < 3; k++) {
      out.corners.push(x + (k === 1 ? size : 0) + within(-1, 1), y + within(-0.03, 0.03), z + (k === 2 ? size : 0) + within(-1, 1));
      out.texture.push(k, k / 2);
    }
  }
  return out;
}

function meshOf(shape: Shape, textured: boolean): THREE.Mesh {
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute("position", new THREE.Float32BufferAttribute(shape.corners, 3));
  if (textured) geometry.setAttribute("uv", new THREE.Float32BufferAttribute(shape.texture, 2));
  const mesh = new THREE.Mesh(geometry);
  if (chance(0.5)) {
    mesh.position.set(within(-3, 3), within(-0.02, 0.02), within(-3, 3));
    mesh.quaternion.set(within(-0.01, 0.01), within(-1, 1), within(-0.01, 0.01), within(0.1, 1)).normalize();
    mesh.scale.set(within(0.8, 1.2), within(0.9, 1.1), within(0.8, 1.2));
  }
  return mesh;
}

/** The usual one, and one with the Test Pad's kerbs, which are rows of blocks */
const BLOCKS: SurfaceTableOverrides = { kerb: { bumpHeightM: 0.016, bumpLengthM: 0.8, bumpRise: 0.8125 }, sausage: { maxRiseM: 0.08 } };
const TABLES: SurfaceTable[] = [resolveSurfaceTable(), resolveSurfaceTable(BLOCKS)];

const names = new Map<string, number>();
for (let i = 0; i < 40; i++) names.set(`layer ${i}`, i);

function ground(number: number): TrackColliderQuery {
  const layers: THREE.Object3D[] = [];
  const total = count(3, 14);
  for (let i = 0; i < total; i++) {
    const data: Record<string, unknown> = {};
    const coarse = i === 0 || chance(0.1);
    const kind = KINDS[count(0, 6)];
    const raised = kind === "kerb" || kind === "sausage";
    if (!coarse || chance(0.3)) if (chance(0.95)) data.surface = kind;
    if (coarse) data.collider = "road";
    if (chance(0.3)) data.grip = within(0.3, 1.1);
    if (chance(0.3)) data.maxRiseM = within(0, 0.2);
    if (chance(0.3)) data.uvScaleM = within(-1, 12);
    if (chance(0.12)) data.overrideGround = true;
    if (chance(0.1)) data.fallbackGround = true;
    // Some on a bridge, and several at just the same height
    const level = chance(0.2) ? within(-3, 6) : count(-1, 1) * 0.02;
    const x = within(-30, 0);
    const z = within(-30, 0);
    const y = level + (raised ? within(-0.04, 0.2) : 0);
    // Some as steep as walls
    const rough = chance(0.4) ? 0 : chance(0.2) ? within(0, 5) : within(0, raised ? 0.15 : 0.04);
    const shape = chance(0.15)
      ? pile(x, y, z, count(8, 30), within(20, 40))
      : chance(0.7)
      ? field(x, y, z, count(2, 14), count(2, 14), chance(0.2) ? within(0.1, 0.5) : within(2, 5), rough)
      : heap(x, y, z, count(1, 80), within(2, 30), rough * 4);
    const mesh = meshOf(shape, chance(0.85));
    mesh.name = `layer ${i}`;
    mesh.userData = data;
    layers.push(mesh);
  }
  return new TrackColliderQuery(layers.map((object) => ({ object })), TABLES[number % 2], { conformSurfaces: number % 3 === 0 });
}

let circuit: TrackColliderQuery;
const seen: Record<string, number> = {};
const tally = (what: string) => (seen[what] = (seen[what] ?? 0) + 1);

// ---- Barriers

/** Runs of posts and rails: some nearly straight, some with sharp corners, and loose triangles among them */
function barriers(): TrackWallQuery {
  const meshes: THREE.Mesh[] = [];
  for (let run = count(3, 9); run > 0; run--) {
    const shape: Shape = { corners: [], texture: [] };
    let x = within(-9, 9);
    let z = within(-9, 9);
    let way = within(-3, 3);
    const bend = chance(0.6) ? 0.3 : 2.5;
    const low = within(-1, 0.5);
    const high = low + within(0.3, 2);
    for (let piece = count(1, 14); piece > 0; piece--) {
      way += within(-bend, bend);
      const size = chance(0.1) ? within(0, 0.1) : within(0.3, 7);
      const nextX = x + Math.cos(way) * size;
      const nextZ = z + Math.sin(way) * size;
      shape.corners.push(x, low, z, nextX, low, nextZ, nextX, high, nextZ);
      shape.corners.push(x, low, z, nextX, high, nextZ, x, high, z);
      x = nextX;
      z = nextZ;
    }
    meshes.push(meshOf(shape, false));
  }
  meshes.push(meshOf(heap(-8, 0.5, -8, count(0, 5), 16, 1), false));
  return new TrackWallQuery(meshes);
}

let walls: TrackWallQuery;
const ids = new Int32Array(256);

/** The corners round a car, and its sides */
let corners: { x: number; z: number }[] = [];
const edges = new Float64Array(64 * OUTLINE_EDGE_STRIDE);
function outline(): void {
  const points = Array.from({ length: count(3, 14) }, () => ({ x: within(-1.2, 1.2), z: within(-2.6, 2.6) }));
  points.push({ x: 1, z: 2 }, { x: -1, z: 2 }, { x: 1, z: -2 }, { x: -1, z: -2 });
  corners = convexHullIndices(points).map((i) => points[i]);
  writeOutlineEdges(Float64Array.from(corners.flatMap((c) => [c.x, c.z])), corners.length, edges);
}

// ---- The ground of a circuit's samples

function samplesGround(id: string, file: string): (i: number) => number[] {
  let raw: RawTrackJson | null = null;
  let query: TrackSampleGroundQuery;
  let s = 0;
  return (i) => {
    if (!raw) {
      raw = JSON.parse(readFileSync(file, "utf8")) as RawTrackJson;
      setActiveTrack(id, raw);
      query = new TrackSampleGroundQuery(getActiveTrackData());
      s = 0;
    }
    const track = getActiveTrackData();
    // A drive, put back somewhere else now and then
    s = i % 100 === 0 ? within(0, track.totalLengthM) : s + within(0, 2);
    const p = track.getSampleAtDistance(s);
    const lateral = within(-25, 25) * (i % 3 === 0 ? 1 : 0.4);
    const hit = createGroundHit();
    const found = query.query(p.position.x + p.binormal.x * lateral, p.position.z + p.binormal.z * lateral, p.position.y + within(-1, 6), hit);
    if (found) tally(`${id} ${hit.surface}`);
    return hitOf(found, hit, 0);
  };
}

// ---- What is in the file

/** Wrong in every way that is to be ignored */
const ODD = {
  road: { friction: "0.5", wetFriction: 0.9, validTrack: 0, extra: 3, bumpRise: 0.5 }, kerb: { bumpHeightM: 0.016, bumpLengthM: 1, bumpRise: 0.8125, validTrack: false },
  sausage: null, runoff: 5, pitlane: { validTrack: true, maxRiseM: 0.25, vibration: null }, grass: [1, 2], gravel: { rollingResistance: 0.75, friction: 0.25, vibration: 0.35, bumpHeightM: 0.011, bumpLengthM: 1.7, bumpRise: 0.6 },
  constructor: { friction: 0.1 }, snow: { friction: 0.2 },
};

const random = (): SurfaceProps => ({
  ...DEFAULT_SURFACE_TABLE.road, rollingResistance: around(0, 0.6), bumpHeightM: around(-0.001, 0.02), bumpLengthM: around(-0.1, 3),
  bumpRise: chance(0.5) ? 0 : around(0, 1),
});

console.log(`constexpr const char* kOddSurfaces = R"(${JSON.stringify(ODD)})";`);
printFingerprints("ground-reference.ts", COUNT, {
  usualSurfaces: (i) => (i === 0 ? KINDS.flatMap((k) => traitsOf(DEFAULT_SURFACE_TABLE[k])) : []),
  oddSurfaces: (i) => {
    if (i > 0) return [];
    const table = resolveSurfaceTable(ODD as unknown as SurfaceTableOverrides);
    return KINDS.flatMap((k) => traitsOf(table[k]));
  },
  testPadSurfaces: (i) => {
    if (i > 0) return [];
    setActiveTrack("test_pad", JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson);
    return KINDS.flatMap((k) => traitsOf(getActiveSurfaceTable()[k]));
  },
  ploughDrag: () => {
    const props = random();
    return surfaceDragN(props.rollingResistance, around(-100, 9000), around(-1, 70));
  },
  kerbHeight: () => kerbProfileM(around(-0.5, 1.6)),
  bumpAt: () => {
    const props = random();
    return surfaceRippleM(props, around(-50, 6000), around(0, 1));
  },

  meshGround: (i) => {
    if (i % ASKED === 0) circuit = ground(i / ASKED);
    const hit = createGroundHit();
    const x = around(-35, 35);
    const z = around(-35, 35);
    const found = circuit.query(x, z, around(-2, 8), hit);
    tally(found ? hit.surface : "nothing");
    return hitOf(found, hit, names.get(hit.source) ?? -1);
  },
  meshGroundEach: (i) => {
    if (i % ASKED === 0) circuit = ground(i / ASKED);
    const x = within(-30, 30);
    const z = within(-30, 30);
    const spread = i % 2 === 0 ? 0.3 : 6;
    const places = count(0, 8);
    const full = count(0, places);
    const xs: number[] = [];
    const zs: number[] = [];
    for (let k = 0; k < places; k++) {
      xs.push(x + around(-spread, spread));
      zs.push(z + around(-spread, spread));
    }
    const hits = Array.from({ length: 8 }, createGroundHit);
    const found = circuit.queryMany(xs, zs, places, within(-2, 8), hits, full);
    const out = [found];
    for (let k = 0; k < places; k++) if ((found >> k) & 1) out.push(...(k < full ? hitOf(true, hits[k], names.get(hits[k].source) ?? -1) : [hits[k].height]));
    return out;
  },
  groundWithoutKerbs: (i) => {
    if (i % ASKED === 0) circuit = ground(i / ASKED);
    const hit = createGroundHit();
    const x = within(-32, 32);
    const z = within(-32, 32);
    const found = circuit.queryBase(x, z, within(-2, 8), hit);
    return hitOf(found, hit, names.get(hit.source) ?? -1);
  },
  testPadGround: samplesGround("test_pad", "test-content/tracks/test_pad/track_data.json"),
  hillyGround: samplesGround("hilly_track", "native/tests/hilly_track.json"),

  wallFaces: (i) => (i % ASKED === 0 ? Array.from(barriers().segments) : []),
  nearWalls: (i) => {
    if (i % ASKED === 0) walls = barriers();
    const x = around(-25, 25);
    const z = around(-25, 25);
    const radius = around(0, 8);
    const out = i % 4 === 0 ? new Int32Array(3) : ids;
    const n = walls.near(x, z, radius, out);
    return [n, ...out.subarray(0, n)];
  },
  convexHull: () => {
    const points = Array.from({ length: count(0, 12) }, () => ({ x: count(-3, 3) * 0.5, z: within(-1, 1) < 0 ? count(-3, 3) : within(-3, 3) }));
    return convexHullIndices(points);
  },
  outlineEdges: () => {
    outline();
    return Array.from(edges.subarray(0, corners.length * OUTLINE_EDGE_STRIDE));
  },
  cornerContact: (i) => {
    if (i % ASKED === 0) walls = barriers();
    const x = within(-10, 10);
    const z = within(-10, 10);
    const n = walls.near(x, z, 4, ids);
    const px = x + within(-2.5, 2.5);
    const pz = z + within(-2.5, 2.5);
    const py = within(-1.5, 3);
    const step = i % 2 === 0 ? 0.2 : 2;
    const fromX = px + within(-step, step);
    const fromZ = pz + within(-step, step);
    const hit = createWallHit();
    const depth = wallCornerContact(walls, ids, n, px, py, pz, fromX, fromZ, x, z, 0.3, hit);
    tally(depth > 0 ? "corner hit" : "corner clear");
    return depth === 0 ? 0 : [depth, hit.nx, hit.nz];
  },
  endInOutline: (i) => {
    if (i % ASKED === 0) walls = barriers();
    outline();
    const x = within(-10, 10);
    const z = within(-10, 10);
    const n = walls.near(x, z, 4, ids);
    const hit = createWallEndHit();
    const radius = i % 5 === 0 ? 1.5 : 3;
    const depth = wallEndInOutline(walls, ids, n, x, z, within(-1.5, 3), edges, corners.length, radius, 0.3, hit);
    tally(depth > 0 ? "end hit" : "end clear");
    return depth === 0 ? 0 : [depth, hit.nx, hit.nz, hit.x, hit.z];
  },
  firstCrossing: (i) => {
    if (i % ASKED === 0) walls = barriers();
    const x = within(-10, 10);
    const z = within(-10, 10);
    const n = walls.near(x, z, 4, ids);
    const hit = createWallHit();
    const toX = x + within(-4, 4);
    const toZ = z + within(-4, 4);
    const share = wallSweep(walls, ids, n, x, z, toX, toZ, within(-1.5, 3), 0.3, hit);
    tally(share >= 0 ? "crossing" : "no crossing");
    return share < 0 ? -1 : [share, hit.depth, hit.nx, hit.nz];
  },
});
console.error(seen);
