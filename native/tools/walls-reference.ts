/**
 * What the web makes of a circuit's barriers, for tests/walls_test.cpp:
 * - pit lanes (`PitLaneModel.build`, src/lib/sim/pit/pit-lane.ts) made up beside the Test Pad's and the hilly circuit's
 *   laps: the porter's (v1) and the export script's (v2), with boxes of their own or laid out, entries that aren't
 *   points, run the wrong way, too short, none, and on a hill climb. Each lane's fields, its lap positions and points
 *   along it, and which wall faces around it `pitLaneWallExcluder` leaves out;
 * - `tests/wall_models.glb`, written here from a fixed seed: wall colliders and drawn barriers along the Test Pad's lap
 *   (`TrackWallQuery.fromTrackRoot` with the game's `roadFacing`), tagged and named every way the web reads, nested,
 *   turned, scaled, stored as whole numbers or without indices, with faces too short, steep, facing away, and across a
 *   made-up pit lane; rails in faces about as short as a wall's may be, alone and joined into runs. Barriers that are
 *   walls in some areas only (`barrierAreas`). The walls' faces and `near` answers, with and without the lane, and with other barrier names;
 * - the Test Pad's made-up model (tools/pad-model.ts) as the driven-car reference reads its walls.
 *
 * Until step 6.8 ends it is made with upstream's newer code, in a checkout of upstream's main with this folder and
 * `native/tests` copied into it.
 *
 * From the repository's root:
 *   npx tsx native/tools/walls-reference.ts > native/tests/walls_reference.json
 * For a circuit of one's own (never commit what comes of a mod), its pit lane and walls as `trackColliders` builds them
 * before the pit road (step 6.4):
 *   CIRCUIT=path/to/track_data.json MODEL=path/to.glb npx tsx native/tools/walls-reference.ts > that.json
 */
import * as THREE from "three";
import { readFileSync, writeFileSync } from "node:fs";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { pitLaneWallExcluder, TrackWallQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { PitLaneModel, type PitLaneData } from "../../src/lib/sim/pit/pit-lane";
import { roadFacing } from "../../src/lib/sim/track-colliders";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";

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
const rnd = random(20261222);
const pick = <T>(list: readonly T[]): T => list[Math.floor(rnd() * list.length)];
const within = (a: number, b: number) => a + rnd() * (b - a);

const CIRCUITS = { pad: "test-content/tracks/test_pad/track_data.json", hilly: "native/tests/hilly_track.json" } as const;
type Circuit = keyof typeof CIRCUITS;
const base = (c: Circuit) => JSON.parse(readFileSync(CIRCUITS[c], "utf8")) as RawTrackJson & { metadata: Record<string, unknown>; pitLane?: unknown };

/** The circuit with this pit lane (and box count, and a hill climb), made the active one */
function withLane(c: Circuit, lane: unknown, pitboxes?: unknown, climb?: boolean) {
  const raw = base(c);
  raw.pitLane = lane;
  if (pitboxes !== undefined) raw.metadata.pitboxes = pitboxes;
  else delete raw.metadata.pitboxes;
  if (climb) raw.metadata.pointToPoint = { finishS: raw.metadata.lengthMeters as number * 0.8, endS: raw.metadata.lengthMeters as number * 0.9, startS: raw.metadata.lengthMeters as number * 0.95 };
  setActiveTrack(c === "pad" ? "test_pad" : "hilly", raw);
  return getActiveTrackData(1200);
}

/** A point `lateral` m right of the lap's centre line `s` m round it */
function beside(track: ReturnType<typeof getActiveTrackData>, s: number, lateral: number): [number, number, number] {
  const q = track.getSampleAtDistance(((s % track.totalLengthM) + track.totalLengthM) % track.totalLengthM);
  const bl = Math.hypot(q.binormal.x, q.binormal.z) || 1;
  return [q.position.x + (q.binormal.x / bl) * lateral, q.position.y, q.position.z + (q.binormal.z / bl) * lateral];
}

/** A made-up pit lane beside the lap: on the road before and after, off to one side between */
function madeLane(track: ReturnType<typeof getActiveTrackData>, k: number): { data: Record<string, unknown>; pitboxes?: unknown; climb?: boolean } {
  const L = track.totalLengthM;
  const side = rnd() < 0.5 ? 1 : -1;
  // Now and then a lane that turns off steeply, crosses the road to leave or to rejoin it, zigzags across it, or whose
  // points go back and forth along it
  const kind = pick(["plain", "plain", "plain", "steep", "crossIn", "crossOut", "zigzag", "jitter"] as const);
  const off = (kind === "steep" ? within(12, 35) : within(3, 16)) * side;
  const from = within(0, L);
  const run = k % 17 === 5 ? within(40, 110) : within(150, Math.min(700, L * 0.45));
  const ramp = kind === "steep" ? within(3, 10) : within(15, 60);
  const lead = within(0, 120);
  const step = pick([1, 3, 5, 9, 17, 30]);
  const edge = track.getSampleAtDistance(0).width / 2;
  const points: unknown[] = [];
  let zig = 1;
  for (let d = -lead; d <= run + ramp * 2 + lead; d += step * within(0.6, 1.4)) {
    const t = d < 0 ? 0 : d < ramp ? d / ramp : d < ramp + run ? 1 : d < ramp * 2 + run ? 1 - (d - ramp - run) / ramp : 0;
    let lateral = off * t;
    if (kind === "crossIn" && d >= 0 && d < ramp) lateral = -side * (edge + within(2.5, 5));
    if (kind === "crossOut" && d >= ramp + run && d < ramp * 2 + run + lead * 0.5) lateral = -side * (edge + within(0.6, 1.8));
    if (kind === "zigzag" && t > 0) lateral = (zig = -zig) * Math.abs(off);
    const jitter = kind === "jitter" ? within(-1.5, 1.5) * Math.min(step, 3) : 0;
    const p = beside(track, from + d + jitter, lateral + within(-0.3, 0.3));
    points.push([p[0], p[1] + within(-0.05, 0.05), p[2]]);
    // Now and then a point twice, a point with more numbers, or entries that aren't points
    if (rnd() < 0.03) points.push([p[0], p[1], p[2]]);
    if (rnd() < 0.02) points.push([...p, 7]);
    if (rnd() < 0.02) points.push(pick([null, "x", [1, 2], [1, "2", 3], { x: 1 }]));
  }
  if (k % 19 === 7) points.reverse();
  if (k % 23 === 11) points.length = Math.min(points.length, 5);
  // Five and six points far apart: too few, and just enough
  if (k % 23 === 12 || k % 23 === 13) {
    points.length = 0;
    const at = [-lead, ramp, ramp + run * 0.4, ramp + run * 0.7, ramp + run, ramp * 2 + run + lead].slice(k % 23 === 12 ? 1 : 0);
    for (const d of at) points.push(beside(track, from + d, d < 0 || d > ramp + run ? 0 : off));
  }
  const data: Record<string, unknown> = { centerline: points, widthM: 8 };
  if (kind === "zigzag") data.v = 2;
  if (rnd() < 0.5) data.entryS = rnd() < 0.8 ? ((from - lead) % L + L) % L : "near";
  if (rnd() < 0.5) {
    data.v = rnd() < 0.9 ? 2 : "2";
    const along = ramp * 0.5 + lead;
    if (rnd() < 0.85) data.leaveM = rnd() < 0.9 ? (rnd() < 0.15 ? -within(1, 30) : along + within(-10, 10)) : "start";
    if (rnd() < 0.85) data.rejoinM = rnd() < 0.9 ? along + run + ramp + within(-10, 30) : null;
    if (rnd() < 0.6) data.limitStartM = along + within(-5, 40);
    if (rnd() < 0.6) data.limitEndM = along + run + ramp - within(-5, 40);
  }
  if (rnd() < 0.5) data.limitKmh = pick([20, 30, 60, 80, 120, 130, "80", null]);
  if (rnd() < 0.6) {
    const boxes: unknown[] = [];
    const count = pick([0, 2, 3, 4, 8, 20, 30]);
    for (let b = 0; b < count; b++) {
      const p = beside(track, from + lead + ramp + within(-20, run + 20), off + side * within(2, 6));
      boxes.push(rnd() < 0.05 ? pick([[1, 2, 3], null, [p[0], p[1], "z", 0]]) : [p[0], p[1], p[2], within(-3, 3)]);
    }
    data.boxes = rnd() < 0.05 ? { not: "a list" } : boxes;
  }
  if (k % 29 === 13) data.none = pick([true, 1, "yes", {}, false, 0, ""]);
  return { data, pitboxes: rnd() < 0.5 ? pick([8, 12, 24, 44, 19.5, null, "24", " 12 ", "", "0x10", "1e1", "x", true, false, [30]]) : undefined, climb: k % 31 === 17 };
}

/** Lanes on the Test Pad's straight (z = 0, x -200 to 250), on whole metres: two runs off the road exactly as long */
function evenLanes() {
  const out: Record<string, unknown>[] = [];
  for (const z of [12, -12])
    for (const second of [120, 120.5, 119]) {
      const up = (x: number, length: number) => [[x, 0, 0], [x, 0, z], [x + length, 0, z], [x + length, 0, 0]];
      out.push({ centerline: [[-190, 0, 0], ...up(-170, 120), ...up(-30, second), [210, 0, 0]] });
    }
  return out;
}

/** Segments around a lane and its boxes: at its points, across it, along it, at its boxes */
function segmentsNear(lane: PitLaneModel, count: number): number[][] {
  const out: number[][] = [];
  for (let i = 0; i < count; i++) {
    let x: number;
    let z: number;
    if (lane.boxes.length && rnd() < 0.25) {
      const b = pick(lane.boxes);
      [x, z] = [b.x + within(-3, 3), b.z + within(-3, 3)];
    } else {
      const p = lane.pointAt(within(-20, lane.lengthM + 20));
      const o = within(-7, 7);
      [x, z] = [p.x - p.tz * o, p.z + p.tx * o];
    }
    const a = within(0, Math.PI * 2);
    const len = within(0.2, 12);
    out.push([x, z, x + Math.cos(a) * len, z + Math.sin(a) * len]);
  }
  // One far from it all
  out.push([1e5, 1e5, 1e5 + 3, 1e5]);
  return out;
}

function laneCases() {
  const cases: unknown[] = [];
  for (const data of evenLanes()) {
    const lane = withLane("pad", data).pitLane ?? null;
    cases.push({ circuit: "pad", pitLane: data, lane: lane ? laneOf(lane) : null });
  }
  for (const c of ["pad", "hilly"] as const) {
    for (let k = 0; k < 160; k++) {
      const { data, pitboxes, climb } = madeLane(withLane(c, null), k);
      const track = withLane(c, data, pitboxes, climb);
      const lane = track.pitLane ?? null;
      const entry: Record<string, unknown> = { circuit: c, pitLane: data, ...(pitboxes !== undefined ? { pitboxes } : {}), ...(climb ? { climb: true } : {}) };
      if (!lane) {
        cases.push({ ...entry, lane: null });
        continue;
      }
      cases.push({ ...entry, lane: laneOf(lane) });
    }
  }
  return cases;
}

// ---- The made-up wall models

interface Part {
  position: number[];
  triangles: number[];
  /** Whole numbers for fractions of the node's scale (the points within -1..1 of it) */
  quantized?: boolean;
  /** Each triangle's corners of its own, without indices */
  unindexed?: boolean;
}
interface MadeNode {
  name: string;
  extras?: Record<string, unknown>;
  matrix?: THREE.Matrix4;
  parts?: Part[];
  children?: MadeNode[];
}

/** An upright strip along the lap, from `s0` to `s1` m round it, `off` m off the centre line (in the node's space) */
function strip(track: ReturnType<typeof getActiveTrackData>, s0: number, s1: number, off: (s: number) => number, step: number, low: number, high: number, facing: 1 | -1, toLocal: THREE.Matrix4, lean = 0): Part {
  const out: Part = { position: [], triangles: [] };
  const rows = Math.max(1, Math.round((s1 - s0) / step));
  const v = new THREE.Vector3();
  for (let r = 0; r <= rows; r++) {
    const s = s0 + ((s1 - s0) * r) / rows;
    for (const y of [low, high]) {
      const p = beside(track, s, off(s) + (y === high ? lean : 0));
      v.set(p[0], p[1] + y, p[2]).applyMatrix4(toLocal);
      out.position.push(v.x, v.y, v.z);
    }
  }
  for (let r = 0; r < rows; r++) {
    const [a, b, d, e] = [2 * r, 2 * r + 1, 2 * r + 2, 2 * r + 3];
    out.triangles.push(...(facing > 0 ? [a, d, e, a, e, b] : [a, e, d, a, b, e]));
  }
  return out;
}

/** A solid rail: its front `off` m out facing the road, a back 15 cm behind, a top, and its ends' caps */
function rail(track: ReturnType<typeof getActiveTrackData>, s0: number, s1: number, off: number, low: number, high: number, step: number, toLocal: THREE.Matrix4, shape: { lean?: number; teeth?: [amplitude: number, period: number] } = {}): Part {
  const side = Math.sign(off);
  const teeth = shape.teeth;
  // Its line, with teeth if asked (a triangle wave, faces at every angle to the road)
  const line = (s: number) => off + (teeth ? side * teeth[0] * Math.abs(((s / teeth[1]) % 2) - 1) : 0);
  const parts = [
    strip(track, s0, s1, line, step, low, high, side > 0 ? -1 : 1, toLocal, shape.lean ?? 0),
    strip(track, s0, s1, (s) => line(s) + side * 0.15, step, low, high, side > 0 ? 1 : -1, toLocal, shape.lean ?? 0),
  ];
  const out: Part = { position: [], triangles: [] };
  for (const p of parts) {
    const first = out.position.length / 3;
    out.position.push(...p.position);
    out.triangles.push(...p.triangles.map((t) => t + first));
  }
  // The top: the two faces' upper rows joined
  const rows = parts[0].position.length / 6;
  for (let r = 0; r + 1 < rows; r++) out.triangles.push(2 * r + 1, 2 * rows + 2 * r + 1, 2 * rows + 2 * r + 3, 2 * r + 1, 2 * rows + 2 * r + 3, 2 * r + 3);
  // The ends' caps: the faces' end columns joined, 15 cm across
  for (const r of [0, rows - 1]) out.triangles.push(2 * r, 2 * rows + 2 * r, 2 * rows + 2 * r + 1, 2 * r, 2 * rows + 2 * r + 1, 2 * r + 1);
  return out;
}

const SEGMENT = 90;

/** The model's nodes: one stretch of the lap each */
function wallModel(track: ReturnType<typeof getActiveTrackData>): MadeNode[] {
  const L = track.totalLengthM;
  const nodes: MadeNode[] = [];
  const identity = new THREE.Matrix4();
  const drawn: MadeNode[] = [];
  for (let k = 0; k * SEGMENT + 40 < L; k++) {
    const s0 = k * SEGMENT + within(0, 20);
    const s1 = s0 + within(25, SEGMENT - 25);
    const half = track.getSampleAtDistance(s0).width / 2;
    const side = rnd() < 0.5 ? 1 : -1;
    const off = side * (half + within(1, 10));
    const step = pick([0.3, 0.4, 1, 2.5, 6]);
    const kind = k % 9;
    // A node turned and scaled now and then, its points given in its own space
    const turned = rnd() < 0.3;
    const matrix = turned
      ? new THREE.Matrix4().compose(new THREE.Vector3(within(-3, 3), within(-1, 1), within(-3, 3)), new THREE.Quaternion().setFromEuler(new THREE.Euler(0, within(-1, 1), 0)), new THREE.Vector3(within(0.8, 1.3), within(0.8, 1.3), within(0.8, 1.3)))
      : undefined;
    const local = matrix ? matrix.clone().invert() : identity;
    const wiggle = (s: number) => off + 0.4 * Math.sin(s / 7);
    if (kind === 0) nodes.push({ name: `Track_Collider_Wall_${side > 0 ? "Right" : "Left"}_${k}`, extras: { hidden: true }, matrix, parts: [strip(track, s0, s1, wiggle, step, -0.5, within(0.4, 2), 1, local)] });
    if (kind === 1) nodes.push({ name: `Barrier_${k}`, extras: { collider: "wall" }, matrix, parts: [strip(track, s0, s1, wiggle, step, -0.3, 1, -1, local)] });
    if (kind === 2)
      // A wall within a wall: its faces met twice, kept once; and a part tagged otherwise beside it
      nodes.push({
        name: `Track_Collider_Wall_Group_${k}`,
        children: [
          { name: `Track_Collider_Wall_Inner_${k}`, parts: [strip(track, s0, s1, () => off, step, -0.5, 1, 1, identity)] },
          { name: `Not_A_Wall_${k}`, extras: { collider: "walls" }, parts: [strip(track, s0, s1, () => off * 1.2, step, -0.5, 1, 1, identity)] },
        ],
      });
    if (kind === 3) {
      // Stored as whole numbers for fractions of its node's scale
      const centre = beside(track, (s0 + s1) / 2, off);
      const scale = 60;
      const m = new THREE.Matrix4().compose(new THREE.Vector3(...centre), new THREE.Quaternion(), new THREE.Vector3(scale, scale, scale));
      nodes.push({ name: `Track_Collider_Wall_Packed_${k}`, matrix: m, parts: [{ ...strip(track, s0, s1, wiggle, step, -0.5, 1.2, 1, m.clone().invert()), quantized: true }] });
    }
    if (kind === 4) nodes.push({ name: `Track_Collider_Wall_Loose_${k}`, parts: [{ ...strip(track, s0, s1, wiggle, step, -0.5, 1.2, 1, identity), unindexed: true }] });
    if (kind === 5) {
      // Faces too short for a wall (5 cm and 30 cm along), a sloped one, and one with no area
      const p = beside(track, s0, off);
      const q = beside(track, s0 + 0.04, off);
      const r = beside(track, s0 + 0.3, off);
      nodes.push({
        name: `Track_Collider_Wall_Bits_${k}`,
        parts: [{
          position: [...p, ...q, q[0], q[1] + 1, q[2], ...p, ...r, r[0], r[1] + 1, r[2], ...p, ...p, ...p, ...p, ...r, r[0] + 0.5, r[1] + 0.2, r[2] + 0.5],
          triangles: [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11],
        }],
      });
    }
    if (kind >= 6) {
      // Drawn rails, by names the circuit lists and some it doesn't
      const name = pick(["Armco", "Armco_chunk0", "Armco_chunk12", "Armco_chunk", "Armco_chunkX", "Armco_chunk1b", "Tecpro", "Rail", "Fence"]);
      // Upright, leaning (its faces up to 0.8 of the way to flat) or toothed
      const height = within(0.6, 1.5);
      const shape = pick([{}, { lean: within(-1, 1) * height * 1.4 }, { teeth: [within(0.5, 9), within(2, 4)] as [number, number] }]);
      drawn.push({ name: `${name}`, matrix, parts: [rail(track, s0, s1, off, within(0, 0.4), height, rnd() < 0.5 && "teeth" in shape ? 1 : step, local, shape)] });
      if (rnd() < 0.3)
        // A rail of two parts (Three.js makes a group of meshes of it), and a mesh inside a listed one's node
        drawn.push({ name: "Tecpro", parts: [rail(track, s0, s1, -off, 0, 1, step, identity), strip(track, s0, s1, () => -off * 1.3, step, 0, 1, 1, identity)] });
    }
  }
  // (Names given twice are made unique by Three.js, "Armco" then "Armco_1", which no barrier list names: these have
  // their own.) By the pit lane down the main straight (see `padLane`): across its mouth, through it, and at its boxes
  drawn.push({ name: "Armco_chunk30", parts: [rail(track, L - 235, L - 165, 5, 0, 1, 1, identity)] });
  drawn.push({ name: "Armco_chunk7", parts: [rail(track, L - 150, L + 150, 9.5, 0, 1, 2.5, identity)] });
  drawn.push({ name: "Tecpro_chunk1", parts: [rail(track, L - 120, L + 60, 14.6, 0, 1, 1, identity)] });
  // Teeth whose faces turn from the road by just under and just over `roadFacing`'s limit (0.5)
  drawn.push({ name: "Armco_chunk21", parts: [rail(track, 460, 540, -9, 0, 1, 0.25, identity, { teeth: [6, 3] })] });
  drawn.push({ name: "Armco_chunk22", parts: [rail(track, 470, 530, 10, 0, 1, 0.25, identity, { teeth: [5.4, 3] })] });
  // Rails in faces of about 0.2 and 0.45 m, the shortest that count joined in a run and alone, and runs of about 1 m
  let at = 560;
  let chunk = 40;
  for (const face of [0.15, 0.17, 0.174, 0.178, 0.182, 0.186, 0.19, 0.194, 0.198, 0.202, 0.206, 0.21, 0.214, 0.22, 0.23, 0.3, 0.44, 0.448, 0.452, 0.46, 0.5])
    for (const faces of face < 0.24 ? [2, 7] : [1, 2, 3, 4, 5, 6]) {
      drawn.push({ name: `Armco_chunk${chunk++}`, parts: [rail(track, at, at + face * faces, pick([-9, 8]), 0, 1, face, identity)] });
      at += face * faces + within(3, 6);
    }
  // Two rails, each too short, their ends together, a few millimetres apart and further
  for (const gap of [0, 0, 0.002, 0.004, 0.006, 0.008, 0.012, 0.02, 0.05]) {
    for (const [from, name] of [[at, "Armco"], [at + 0.6 + gap, "Tecpro"]] as const)
      drawn.push({ name: `${name}_chunk${chunk++}`, parts: [strip(track, from, from + 0.6, () => 8, 0.3, 0, 1, -1, identity)] });
    at += within(5, 8);
  }
  return [...nodes, { name: "Track_Model", children: drawn }];
}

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
  const meshes: Record<string, unknown>[] = [];
  const nodes: Record<string, unknown>[] = [];
  const primitive = (p: Part) => {
    let position = p.position;
    let triangles = p.triangles;
    if (p.unindexed) {
      position = triangles.flatMap((t) => position.slice(t * 3, t * 3 + 3));
      triangles = [];
    }
    const count = position.length / 3;
    let POSITION: number;
    if (p.quantized) {
      const whole = new Int16Array(count * 4);
      position.forEach((v, i) => (whole[Math.floor(i / 3) * 4 + (i % 3)] = Math.round(Math.max(-1, Math.min(1, v)) * 32767)));
      POSITION = accessor({ bufferView: view(Buffer.from(whole.buffer), 8), componentType: 5122, normalized: true, count, type: "VEC3", min: [-1, -1, -1], max: [1, 1, 1] });
    } else {
      const f = Float32Array.from(position);
      const min = [Infinity, Infinity, Infinity];
      const max = [-Infinity, -Infinity, -Infinity];
      f.forEach((v, i) => {
        min[i % 3] = Math.min(min[i % 3], v);
        max[i % 3] = Math.max(max[i % 3], v);
      });
      POSITION = accessor({ bufferView: view(Buffer.from(f.buffer)), componentType: 5126, count, type: "VEC3", min, max });
    }
    const normals = Float32Array.from({ length: count * 3 }, (_, i) => (i % 3 === 1 ? 1 : 0));
    const out: Record<string, unknown> = { attributes: { POSITION, NORMAL: accessor({ bufferView: view(Buffer.from(normals.buffer)), componentType: 5126, count, type: "VEC3" }) }, material: 0 };
    if (!p.unindexed) out.indices = accessor({ bufferView: view(Buffer.from(Uint32Array.from(triangles).buffer)), componentType: 5125, count: triangles.length, type: "SCALAR" });
    return out;
  };
  const add = (n: MadeNode): number => {
    const node: Record<string, unknown> = { name: n.name };
    if (n.extras) node.extras = n.extras;
    if (n.matrix) node.matrix = n.matrix.elements.slice();
    if (n.parts) {
      meshes.push({ name: n.name, primitives: n.parts.map(primitive) });
      node.mesh = meshes.length - 1;
    }
    const at = nodes.length;
    nodes.push(node);
    if (n.children?.length) node.children = n.children.map(add);
    return at;
  };
  const top = roots.map(add);
  const json: Record<string, unknown> = {
    asset: { version: "2.0" },
    extensionsUsed: ["KHR_mesh_quantization"],
    materials: [{ name: "plain" }],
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

async function load(glb: Buffer): Promise<THREE.Group> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // No pictures in Node, and walls need none: the texture extensions are left out and every texture is a blank one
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

interface Area {
  meshes: string[];
  within: [number, number][];
}

/** Areas over stretches of the lap: outlines of many shapes, some lying over each other, one with no points */
function madeAreas(track: ReturnType<typeof getActiveTrackData>): Area[] {
  const names = ["Armco", "Tecpro", "Rail", "Fence", "Armco_chunk7", "Armco_chunk", "Track_Collider_Wall"];
  const out: Area[] = [{ meshes: ["Armco"], within: [] }];
  for (let i = 0; i < 24; i++) {
    const c = beside(track, within(0, track.totalLengthM), within(-12, 12));
    const corners = pick([3, 4, 4, 5, 9]);
    const turn = within(0, Math.PI);
    // Round their middle in order, or (crossing itself) every second one first
    const order = Array.from({ length: corners }, (_, k) => (corners === 5 ? (k * 2) % 5 : k));
    const size = within(10, 90);
    out.push({
      meshes: Array.from({ length: pick([1, 2, 3]) }, () => pick(names)),
      within: order.map((k) => {
        const r = size * (corners === 9 ? within(0.3, 1) : 1);
        const a = turn + (k / corners) * Math.PI * 2;
        return [c[0] + Math.cos(a) * r, c[2] + Math.sin(a) * r];
      }),
    });
  }
  return out;
}

/** The walls' faces, and which are near made-up places */
function wallsOf(root: THREE.Object3D, barriers: string[] | undefined, lane: PitLaneModel | null | undefined, areas?: Area[]) {
  const walls = TrackWallQuery.fromTrackRoot(root, barriers, roadFacing, pitLaneWallExcluder(lane), areas);
  const out = new Int32Array(64);
  const track = getActiveTrackData(1200);
  const near: unknown[] = [];
  for (let i = 0; i < 400; i++) {
    const p = beside(track, within(0, track.totalLengthM), within(-25, 25));
    const radius = pick([0.5, 2, 5, 12, 40]);
    const n = walls.near(p[0], p[2], radius, out);
    near.push([p[0], p[2], radius, Array.from(out.subarray(0, n))]);
  }
  console.error(`${walls.segmentCount} wall faces${lane ? " (with a pit lane)" : ""}${barriers ? `, drawn ${barriers.join(" ")}` : ""}`);
  return { segments: Array.from(walls.segments), near };
}

const quiet = console.warn;
console.warn = (...args: unknown[]) => {
  if (typeof args[0] === "string" && args[0].includes("Ignoring primitive type .extras")) return;
  quiet(...args);
};

/** The lane's fields and answers, as the test reads them */
function laneOf(lane: PitLaneModel) {
  const along = Array.from({ length: 40 }, () => within(-15, lane.lengthM + 15));
  const filter = pitLaneWallExcluder(lane);
  const segments = segmentsNear(lane, 200);
  return {
    px: Array.from(lane.px),
    py: Array.from(lane.py),
    pz: Array.from(lane.pz),
    cum: Array.from(lane.cum),
    length: lane.lengthM,
    leaveM: lane.leaveM,
    rejoinM: lane.rejoinM,
    limitStartM: lane.limitStartM,
    limitEndM: lane.limitEndM,
    limitKmh: lane.limitKmh,
    boxes: lane.boxes.map((b) => [b.index, b.x, b.y, b.z, b.yawRad, b.laneM, b.offsetM]),
    corridor: lane.corridorM,
    stayCorridor: lane.stayCorridorM,
    leaveTrackS: lane.leaveTrackS,
    rejoinTrackS: lane.rejoinTrackS,
    side: lane.side,
    entrySide: lane.entrySide,
    realBoxes: lane.realBoxes,
    along,
    trackS: along.map((m) => lane.trackSAt(m)),
    points: along.map((m) => {
      const p = lane.pointAt(m);
      return [p.x, p.y, p.z, p.tx, p.tz];
    }),
    segments,
    leftOut: filter ? segments.map((s) => (filter(s[0], s[1], s[2], s[3]) ? "1" : "0")).join("") : null,
  };
}

void (async () => {
  if (process.env.MODEL) {
    const circuit = (await import("node:path")).resolve(process.env.CIRCUIT ?? "");
    const file = (await import("node:path")).resolve(process.env.MODEL);
    const raw = JSON.parse(readFileSync(circuit, "utf8")) as RawTrackJson & { metadata: { mesh?: { barrierMeshes?: string[]; barrierAreas?: Area[] } } };
    setActiveTrack("own", raw);
    const lane = getActiveTrackData(1200).pitLane ?? null;
    const barriers = raw.metadata.mesh?.barrierMeshes;
    const root = await load(readFileSync(file));
    process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/walls-reference.ts", lanes: [{ circuitFile: circuit, lane: lane ? laneOf(lane) : null }], models: [{ circuitFile: circuit, file, barriers: barriers ?? [], ...wallsOf(root, barriers, lane, raw.metadata.mesh?.barrierAreas) }] })}\n`);
    return;
  }
  const lanes = laneCases();
  // The wall models beside the Test Pad, with a pit lane down its main straight where some cross it
  const track = withLane("pad", null);
  const glb = glbOf(wallModel(track));
  writeFileSync("native/tests/wall_models.glb", glb);
  console.error(`native/tests/wall_models.glb: ${glb.length} bytes`);
  const L = track.totalLengthM;
  const lanePoints: number[][] = [];
  for (let d = -40; d <= 420; d += 4) {
    const t = d < 0 ? 0 : d < 40 ? d / 40 : d < 340 ? 1 : d < 380 ? 1 - (d - 340) / 40 : 0;
    lanePoints.push(beside(track, (L - 200 + d) % L, 11 * t + 0.1));
  }
  const padLane = { v: 2, leaveM: 40, rejoinM: 420, centerline: lanePoints, boxes: Array.from({ length: 10 }, (_, b) => [...beside(track, (L - 100 + b * 15) % L, 15), 0]) };
  const models: unknown[] = [];
  for (const [barriers, lane] of [
    [["Armco", "Tecpro"], true],
    [["Armco", "Tecpro"], false],
    [["Armco_chunk0", "Rail"], false],
    [undefined, true],
  ] as const) {
    const t = withLane("pad", lane ? padLane : null);
    const root = await load(glb);
    models.push({ barriers: barriers ?? [], ...(lane ? { pitLane: padLane } : {}), ...wallsOf(root, barriers ? [...barriers] : undefined, t.pitLane) });
  }
  // Barriers that are walls in some areas only, beside some that are walls whole
  for (const [barriers, lane] of [[[], false], [["Tecpro"], true]] as const) {
    const t = withLane("pad", lane ? padLane : null);
    const areas = madeAreas(t);
    models.push({ barriers, areas, ...(lane ? { pitLane: padLane } : {}), ...wallsOf(await load(glb), [...barriers], t.pitLane, areas) });
  }
  // The pad's model, as the driven-car reference reads its walls
  withLane("pad", base("pad").pitLane);
  const pad = await load(readFileSync("native/tests/pad_model.glb"));
  models.push({ padModel: true, barriers: ["Pad_Armco"], ...wallsOf(pad, ["Pad_Armco"], getActiveTrackData(1200).pitLane) });
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/walls-reference.ts", lanes, models })}\n`);
})();
