/**
 * What the web's `trackColliders` (src/lib/sim/track-colliders.ts) adds to a circuit with a pit lane, for
 * tests/pit_road_test.cpp: the pit road as drawn (`buildPitRoad`), the bridge over the pit ground's holes and the walls
 * at its edges (`buildPitLaneGround`), the converted walls no one sees (`invisiblePitWalls`), and the ground and walls
 * it ends with.
 *
 * Writes `tests/pit_models/model_N.glb`, made up from a fixed seed beside the Test Pad's main straight: a road collider,
 * run-off, grass over or under the drawn pit road with holes under its boxes and ending in drop-offs, a kerb and gravel
 * by it, the drawn pit road (terraced, banked, a curb at its edge, seams, two meshes, a sign standing on it, decals,
 * see-through and hidden pieces), and wall colliders across it (one with a drawn wall along it), between it and the lap,
 * and beyond it. The pit lane in each circuit's data. The last two are for driving (driven-car-reference.ts): ground all
 * round the lap, and nothing across a clear pit road, right of the lap and left of it.
 *
 * Until step 6.8 ends it is made with upstream's newer code, in a checkout of upstream's main with this folder and
 * `native/tests` copied into it.
 *
 * From the repository's root:
 *   npx tsx native/tools/pit-road-reference.ts > native/tests/pit_road_reference.json
 * For a circuit of one's own (never commit what comes of a mod):
 *   CIRCUIT=path/to/track_data.json MODEL=path/to.glb npx tsx native/tools/pit-road-reference.ts > that.json
 * FULL=1 writes the added meshes' corners too, not only their hashes.
 */
import * as THREE from "three";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { createGroundHit } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { trackColliders } from "../../src/lib/sim/track-colliders";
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
const rnd = random(20261223);
const pick = <T>(list: readonly T[]): T => list[Math.floor(rnd() * list.length)];
const within = (a: number, b: number) => a + rnd() * (b - a);

const PAD = "test-content/tracks/test_pad/track_data.json";
type Track = ReturnType<typeof getActiveTrackData>;

/** A point `lateral` m right of the lap's centre line `s` m round it */
function beside(track: Track, s: number, lateral: number): [number, number, number] {
  const q = track.getSampleAtDistance(((s % track.totalLengthM) + track.totalLengthM) % track.totalLengthM);
  const bl = Math.hypot(q.binormal.x, q.binormal.z) || 1;
  return [q.position.x + (q.binormal.x / bl) * lateral, q.position.y, q.position.z + (q.binormal.z / bl) * lateral];
}

interface Part {
  position: number[];
  triangles: number[];
  material?: number;
}
interface MadeNode {
  name: string;
  extras?: Record<string, unknown>;
  parts?: Part[];
  children?: MadeNode[];
}

/**
 * A sheet over the lap's places from `u0` to `u1` round it (rows `du` apart) and `l0(u)` to `l1(u)` across it
 * (`dl` apart), at `y(u, l)`; a cell with a corner where `y` gives null is left out
 */
function sheet(track: Track, u0: number, u1: number, du: number, l0: (u: number) => number, l1: (u: number) => number, dl: number, y: (u: number, l: number) => number | null): Part {
  const out: Part = { position: [], triangles: [] };
  const rows = Math.max(1, Math.round((u1 - u0) / du));
  const cols = Math.max(1, Math.round(Math.max(...Array.from({ length: rows + 1 }, (_, r) => Math.abs(l1(u0 + ((u1 - u0) * r) / rows) - l0(u0 + ((u1 - u0) * r) / rows)))) / dl));
  const index: (number | null)[] = [];
  for (let r = 0; r <= rows; r++) {
    const u = u0 + ((u1 - u0) * r) / rows;
    for (let c = 0; c <= cols; c++) {
      const l = l0(u) + ((l1(u) - l0(u)) * c) / cols;
      const h = y(u, l);
      if (h === null) {
        index.push(null);
        continue;
      }
      const p = beside(track, u, l);
      index.push(out.position.length / 3);
      out.position.push(p[0], h, p[2]);
    }
  }
  for (let r = 0; r < rows; r++)
    for (let c = 0; c < cols; c++) {
      const [a, b, d, e] = [index[r * (cols + 1) + c], index[r * (cols + 1) + c + 1], index[(r + 1) * (cols + 1) + c], index[(r + 1) * (cols + 1) + c + 1]];
      if (a === null || b === null || d === null || e === null) continue;
      out.triangles.push(a, d, e, a, e, b);
    }
  return out;
}

/** An upright strip along the lap at `l(u)`, from `low` to `high` */
function upright(track: Track, u0: number, u1: number, du: number, l: (u: number) => number, low: number, high: number): Part {
  const out: Part = { position: [], triangles: [] };
  const rows = Math.max(1, Math.round((u1 - u0) / du));
  for (let r = 0; r <= rows; r++) {
    const u = u0 + ((u1 - u0) * r) / rows;
    const p = beside(track, u, l(u));
    out.position.push(p[0], low, p[2], p[0], high, p[2]);
  }
  for (let r = 0; r < rows; r++) out.triangles.push(2 * r, 2 * r + 2, 2 * r + 3, 2 * r, 2 * r + 3, 2 * r + 1);
  return out;
}

/** A box standing on the lap's place (u, l): its four sides and its top */
function block(track: Track, u: number, l: number, size: number, low: number, high: number): Part {
  const out: Part = { position: [], triangles: [] };
  for (const [du, dl] of [[-1, -1], [1, -1], [1, 1], [-1, 1]]) {
    const p = beside(track, u + (du * size) / 2, l + (dl * size) / 2);
    out.position.push(p[0], low, p[2], p[0], high, p[2]);
  }
  for (let i = 0; i < 4; i++) {
    const j = (i + 1) % 4;
    out.triangles.push(2 * i, 2 * j, 2 * j + 1, 2 * i, 2 * j + 1, 2 * i + 1);
  }
  out.triangles.push(1, 3, 5, 1, 5, 7);
  return out;
}

/** The nodes as a GLB, with materials (a see-through one among them) */
function glbOf(roots: MadeNode[], materials: Record<string, unknown>[]): Buffer {
  const chunks: Buffer[] = [];
  let size = 0;
  const bufferViews: Record<string, unknown>[] = [];
  const accessors: Record<string, unknown>[] = [];
  const view = (bytes: Buffer) => {
    while (size % 4) {
      chunks.push(Buffer.alloc(1));
      size++;
    }
    bufferViews.push({ buffer: 0, byteOffset: size, byteLength: bytes.length });
    chunks.push(bytes);
    size += bytes.length;
    return bufferViews.length - 1;
  };
  const accessor = (a: Record<string, unknown>) => (accessors.push(a), accessors.length - 1);
  const meshes: Record<string, unknown>[] = [];
  const nodes: Record<string, unknown>[] = [];
  const primitive = (p: Part) => {
    const count = p.position.length / 3;
    const f = Float32Array.from(p.position);
    const min = [Infinity, Infinity, Infinity];
    const max = [-Infinity, -Infinity, -Infinity];
    f.forEach((v, i) => {
      min[i % 3] = Math.min(min[i % 3], v);
      max[i % 3] = Math.max(max[i % 3], v);
    });
    const small = count < 65536;
    const indices = small ? Uint16Array.from(p.triangles) : Uint32Array.from(p.triangles);
    return {
      attributes: {
        POSITION: accessor({ bufferView: view(Buffer.from(f.buffer)), componentType: 5126, count, type: "VEC3", min, max }),
        // The port's loader wants normals; the colliders read none
        NORMAL: accessor({ bufferView: view(Buffer.from(Float32Array.from({ length: count * 3 }, (_, i) => (i % 3 === 1 ? 1 : 0)).buffer)), componentType: 5126, count, type: "VEC3" }),
      },
      indices: accessor({ bufferView: view(Buffer.from(indices.buffer)), componentType: small ? 5123 : 5125, count: p.triangles.length, type: "SCALAR" }),
      material: p.material ?? 0,
    };
  };
  const add = (n: MadeNode): number => {
    const node: Record<string, unknown> = { name: n.name };
    if (n.extras) node.extras = n.extras;
    const parts = (n.parts ?? []).filter((p) => p.triangles.length);
    if (parts.length) {
      meshes.push({ name: n.name, primitives: parts.map(primitive) });
      node.mesh = meshes.length - 1;
    }
    const at = nodes.length;
    nodes.push(node);
    if (n.children?.length) node.children = n.children.map(add);
    return at;
  };
  const top = roots.map(add);
  const json: Record<string, unknown> = { asset: { version: "2.0" }, materials, meshes, nodes, scenes: [{ nodes: top }], scene: 0, bufferViews, accessors };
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

// ---- A made-up circuit with a pit lane down the Test Pad's main straight (s 1600 m round to 250 m, x -200 to 250)

const H = 7;
const LEAVE = 1630;
const REJOIN = 2010;

function madeCircuit(track: Track, k: number) {
  const side = rnd() < 0.5 ? 1 : -1;
  // A ditch in the run-off beside the lap, past the pit ground's reach: its edge wall is near the lap's road
  const ditch = rnd() < 0.4;
  const off = ditch ? 16.5 : within(12, 16);
  const ramp = within(30, 50);
  const lane = (u: number) => side * off * Math.max(0, Math.min(1, (u - LEAVE) / ramp, (REJOIN - u) / ramp));
  const away = (u: number) => Math.abs(lane(u));
  // Real boxes, or none (the lane lays out its own)
  const realBoxes = rnd() < 0.6;
  const boxOff = realBoxes ? within(3, 6) : 3.2;
  const boxFrom = within(1700, 1760);
  const boxTo = boxFrom + within(80, 150);
  // The lane's own heights, rising over the ground or dipping under it
  const rise = pick([0, 0, 0.8, -0.5]);
  const hill = (u: number) => rise * Math.sin((Math.PI * Math.max(0, Math.min(REJOIN + 30 - LEAVE + 30, u - LEAVE + 30))) / (REJOIN - LEAVE + 60));
  const centerline: number[][] = [];
  for (let u = LEAVE - 30; u <= REJOIN + 30; u += pick([3, 4, 6])) {
    const p = beside(track, u, lane(u));
    centerline.push([p[0], hill(u), p[2]]);
  }
  // Boxes at uneven offsets, out of order, one on the lane's other side
  const boxes: number[][] = [];
  if (realBoxes) for (let u = boxFrom; u <= boxTo; u += 9) boxes.push([...beside(track, u, lane(u) + side * (boxOff + within(-1.5, 1.5))), 0]);
  if (boxes.length > 3) {
    for (let i = boxes.length - 1; i > 0; i--) {
      const j = Math.floor(rnd() * (i + 1));
      [boxes[i], boxes[j]] = [boxes[j], boxes[i]];
    }
    const u = within(boxFrom, boxTo);
    boxes.push([...beside(track, u, lane(u) - side * within(3, 5)), 0]);
  }
  const pitLane: Record<string, unknown> = { centerline, ...(boxes.length ? { boxes } : {}) };
  if (rnd() < 0.6) Object.assign(pitLane, { v: 2, leaveM: 30 + within(-5, 5), rejoinM: REJOIN - LEAVE + 30 + within(-5, 5) });

  // Heights: the drawn pit road's, terraced and banked, a curb at its outer edge; the grass over or under it
  const yD = pick([0, 0.05, -0.1, 0.2]);
  const terrace = pick([0, 0.006, 0.02]);
  const bank = pick([0, 0.01, -0.02, 0.04]);
  const outer = (u: number) => (away(u) > 1 ? away(u) + boxOff + within(3.5, 6) * 0 + 4.5 : H + 1);
  const curb = pick([0, 0.2, 0.12]);
  const drawnY = (u: number, l: number) => {
    const a = Math.abs(l);
    const along = terrace ? Math.floor(u / 0.75) * terrace * (Math.floor(u / 0.75) % 2 ? 1 : 0.5) : 0;
    const across = bank * Math.max(0, a - away(u));
    return yD + (along % 0.05) + across + (curb && a > outer(u) - 0.6 ? curb : 0);
  };
  let yG = pick([-0.6, -0.1, -0.02, 0.05, 0.3, 0.5]);
  const seam = rnd() < 0.5 ? { from: within(1750, 1850), length: within(10, 40), at: within(1, 4), width: within(0.5, 3) } : null;
  const hole = rnd() < 0.7 ? { from: boxFrom - within(0, 20), to: boxTo + within(0, 20), at: within(1.5, 3), width: within(3, 8) } : null;
  let drop = rnd() < 0.7 ? { from: within(1650, 1800), to: within(1850, 2000), past: within(3, 14) } : null;
  // The grass leaning across the lane, and a lower terrace past a drop-off
  let cross = pick([0, 0.03, 0.06, -0.05]);
  let low = drop && rnd() < 0.6 ? pick([3.5, 4.15, 4.5]) : 0;
  // The last: grass falling away from the lane to a cliff and a terrace below it, past the drop limit from the lane
  // but not from the pit ground's edge
  if (k === 9) {
    drop = { from: 1700, to: 1950, past: 3 };
    cross = -0.05;
    low = 4.15;
    yG = -0.1;
  }
  const grassY = (u: number, l: number): number | null => {
    const a = Math.abs(l);
    if (hole && u >= hole.from && u <= hole.to && a >= away(u) + hole.at && a <= away(u) + hole.at + hole.width) return null;
    if (drop && u >= drop.from && u <= drop.to && a > outer(u) + drop.past) {
      if (!low || a < outer(u) + drop.past + (k === 9 ? 0 : 2)) return null;
      return yG - low;
    }
    const leaning = cross * (Math.abs(l) - away(u));
    return a > away(u) + 1.5 ? yG + leaning + 0.003 * Math.sin(u / 5) : Math.min(yG, drawnY(u, l)) - 0.01;
  };
  const span = (u: number) => side * (away(u) + boxOff + 30);

  const nodes: MadeNode[] = [
    // The lap's collider may start after the lane does or end before it
    { name: "Track_Collider_Road", extras: { collider: "road" }, parts: [sheet(track, LEAVE - 60 + pick([0, 0, 40, 50]), REJOIN + 60 - pick([0, 0, 60, 70]), 4, () => -H - 0.5, () => H + 0.5, 2, () => 0)] },
    { name: "Track_Surface_Runoff", extras: { surface: "runoff" }, parts: [sheet(track, LEAVE - 60, REJOIN + 60, 2, () => side * H, () => side * (H + 3), 0.5, (u, l) => (ditch && u > LEAVE + ramp + 20 && u < LEAVE + ramp + 80 && Math.abs(l) > H + 1.2 && Math.abs(l) < H + 2.2 ? null : 0.01))] },
    { name: "Track_Surface_Grass", extras: { surface: "grass" }, parts: [sheet(track, LEAVE - 60, REJOIN + 60, 2, () => side * (H + 3), span, 2, (u, l) => grassY(u, l))] },
    { name: "Track_Surface_Grass_Far", extras: { surface: "grass" }, parts: [sheet(track, LEAVE - 60, REJOIN + 60, 4, () => -side * (H + 0.5), () => -side * (H + 20), 2, () => 0)] },
    { name: "Track_Surface_Kerb", extras: { surface: "kerb" }, parts: [sheet(track, REJOIN - 30, REJOIN + 40, 1, () => side * (H - 0.3), () => side * (H + 0.8), 0.5, () => 0.03)] },
    { name: "Track_Surface_Gravel", extras: { surface: "gravel" }, parts: [sheet(track, boxFrom + 20, boxFrom + 30, 1, (u) => side * (away(u) + boxOff + 1), (u) => side * (away(u) + boxOff + 3), 0.5, () => yG + 0.02)] },
  ];
  // Ground over the lane, a bridge low above it
  if (rnd() < 0.4) {
    const at = within(1800, 1900);
    nodes.push({ name: "Track_Surface_Grass_Over", extras: { surface: "grass" }, parts: [sheet(track, at, at + 8, 1, (u) => lane(u) - 4, (u) => lane(u) + 4, 1, (u) => hill(u) + 3.5)] });
  }
  // Walls: one across the pit road no one sees, one with a drawn wall along it, one between the pit road and the lap,
  // one beyond it all
  const unseenAt = within(1780, 1800);
  const seenAt = unseenAt + 25;
  const wallY = Math.max(yD, yG);
  nodes.push(
    { name: "Track_Collider_Wall_Unseen", parts: [upright(track, unseenAt, unseenAt + 12, 3, (u) => lane(u) + side * 2.6, wallY - 0.3, wallY + 1.6)] },
    { name: "Track_Collider_Wall_Seen", parts: [upright(track, seenAt, seenAt + 12, 3, (u) => lane(u) + side * 2.6, wallY - 0.3, wallY + 1.6)] },
    { name: "Track_Collider_Wall_PitWall", parts: [upright(track, LEAVE + ramp + 10, REJOIN - ramp - 10, 5, () => side * (H + within(1, 2.5)), -0.5, 1.2)] },
    { name: "Track_Collider_Wall_Outer", extras: { collider: "wall" }, parts: [upright(track, LEAVE, REJOIN, 6, (u) => lane(u) + side * (boxOff + 22), -1, 2)] }
  );

  // More across the pit road, short, some with a drawn wall beside them, nearer or farther, lower or higher
  const scattered: MadeNode[] = [];
  for (let i = 0; i < 8; i++) {
    const at = within(LEAVE + ramp + 5, REJOIN - ramp - 20);
    const lateral = within(-4, boxOff + 5);
    const along = (u: number) => lane(u) + side * lateral;
    const base = Math.max(yD, yG) + within(-0.4, 0.1);
    nodes.push({ name: `Track_Collider_Wall_Pit${i}`, parts: [upright(track, at, at + within(6, 14), 2, along, base, base + within(0.8, 2))] });
    if (rnd() < 0.6) {
      const gap = within(0.1, 0.6);
      const from = base + within(0, 0.4);
      scattered.push({ name: `Pit_Wall_Drawn_${i}`, parts: [upright(track, at, at + 10, 1, (u) => along(u) + side * gap, from, from + within(0.5, 2))] });
    }
  }

  // The drawn model: the lap's asphalt, the pit road (two meshes, split along it, with a seam), the box floors, a
  // sign standing on the road, a decal, a see-through and a hidden piece, and the drawn wall by one collider
  const split = within(1, 2.5);
  const pitInner = (u: number) => side * Math.max(H, away(u) - 5.5);
  const pitMid = (u: number) => side * Math.max(H + 0.5, away(u) + split);
  const pitOuter = (u: number) => side * Math.max(H + 1, outer(u));
  // A seam across the whole pit road, a few metres long
  const across = rnd() < 0.6 ? { from: within(1760, 1900), length: pick([1.8, 2.6, 3.5]) } : null;
  const pieces = across ? [[LEAVE - 10, across.from], [across.from + across.length, REJOIN + 10]] : [[LEAVE - 10, REJOIN + 10]];
  const withSeam = (u: number, l: number) => (seam && u >= seam.from && u <= seam.from + seam.length && Math.abs(l) >= away(u) + seam.at && Math.abs(l) <= away(u) + seam.at + seam.width ? null : drawnY(u, l));
  const drawn: MadeNode[] = [
    { name: "Lap_Asphalt", parts: [sheet(track, LEAVE - 60, REJOIN + 60, 3, () => -H, () => H, 1, () => 0.005)] },
    { name: "Pit_Asphalt_Inner", parts: pieces.map(([a, b]) => sheet(track, a, b, 1.5, pitInner, pitMid, 0.75, withSeam)) },
    { name: "Pit_Asphalt_Outer", parts: pieces.map(([a, b]) => sheet(track, a, b, 1.5, pitMid, pitOuter, 0.75, withSeam)) },
    { name: "Pit_Sign", parts: [block(track, within(1850, 1900), lane(1870) + side * 1.5, 1, yD, yD + within(0.5, 1.2))] },
    { name: "Pit_Decal", extras: { decal: true }, parts: [sheet(track, 1720, 1740, 1, (u) => lane(u) - 1, (u) => lane(u) + 1, 0.5, () => yD + 0.3)] },
    { name: "Pit_Glass", parts: [{ ...sheet(track, 1750, 1760, 1, (u) => lane(u) - 1, (u) => lane(u) + 1, 0.5, () => yD + 0.25), material: 1 }] },
    { name: "Pit_Hidden", extras: { hidden: true }, parts: [sheet(track, 1760, 1770, 1, (u) => lane(u) - 1, (u) => lane(u) + 1, 0.5, () => yD + 0.2)] },
    { name: "Pit_Wall_Drawn", parts: [upright(track, seenAt, seenAt + 12, 1, (u) => lane(u) + side * 2.75, wallY, wallY + 1.2)] },
  ];
  drawn.push(...scattered);
  if (k % 4 === 3) drawn.push({ name: "Track_Model", children: [{ name: "Pit_Patch", parts: [sheet(track, 1900, 1915, 1, (u) => lane(u) - 2, (u) => lane(u) + 2, 0.5, () => yD + 0.1)] }] });
  nodes.push({ name: "Track_Model", children: drawn });
  const mesh = { conformSurfaces: rnd() < 0.5, ...(k % 3 === 1 ? { scanRunoff: true } : {}), ...(rnd() < 0.3 ? { barrierMeshes: ["Pit_Wall_Drawn"] } : {}) };
  return { nodes, pitLane, mesh, pitboxes: realBoxes ? undefined : pick([12, 20, 30]) };
}

const quiet = console.warn;
/** Ground all round the lap, and a pit road with nothing in the way */
function drivableCircuit(track: Track, side: 1 | -1) {
  const L = track.totalLengthM;
  const off = 13;
  const ramp = 45;
  const lane = (u: number) => side * off * Math.max(0, Math.min(1, (u - LEAVE) / ramp, (REJOIN - u) / ramp));
  const away = (u: number) => Math.abs(lane(u));
  const centerline: number[][] = [];
  for (let u = LEAVE - 30; u <= REJOIN + 30; u += 5) {
    const p = beside(track, u, lane(u));
    centerline.push([p[0], 0, p[2]]);
  }
  const boxes: number[][] = [];
  for (let u = 1740; u <= 1860; u += 12) {
    const at = beside(track, u, lane(u) + side * 4.2);
    const on = beside(track, u + 1, lane(u) + side * 4.2);
    boxes.push([...at, Math.atan2(on[0] - at[0], on[2] - at[2])]);
  }
  const pitLane = side > 0 ? { centerline, boxes, v: 2, leaveM: 32, rejoinM: REJOIN - LEAVE + 28, limitKmh: 60 } : { centerline, boxes, limitKmh: 80 };
  const all: [number, number] = [LEAVE - 60, LEAVE - 60 + L];
  const beyond = (u: number) => side * Math.max(H + 0.5, away(u) + 9.5);
  const nodes: MadeNode[] = [
    { name: "Track_Collider_Road", extras: { collider: "road" }, parts: [sheet(track, ...all, 8, () => -H - 0.5, () => H + 0.5, 5, () => 0)] },
    { name: "Track_Surface_Runoff", extras: { surface: "runoff" }, parts: [sheet(track, LEAVE - 60, REJOIN + 60, 8, () => side * H, () => side * (H + 3), 3, () => -0.005)] },
    { name: "Track_Surface_Grass", extras: { surface: "grass" }, parts: [sheet(track, ...all, 8, () => side * (H + 0.4), () => side * 45, 8, () => -0.02), sheet(track, ...all, 8, () => -side * (H + 0.4), () => -side * 30, 8, () => -0.02)] },
    { name: "Track_Collider_Wall_Outer", extras: { collider: "wall" }, parts: [upright(track, LEAVE, REJOIN, 6, (u) => lane(u) + side * 26, -1, 2)] },
    {
      name: "Track_Model",
      children: [
        { name: "Lap_Asphalt", parts: [sheet(track, LEAVE - 60, REJOIN + 60, 6, () => -H, () => H, 7, () => 0.005)] },
        { name: "Pit_Asphalt", parts: [sheet(track, LEAVE - 10, REJOIN + 10, 3, (u) => side * Math.max(H, away(u) - 4), beyond, 1.5, () => 0.03)] },
      ],
    },
  ];
  return { nodes, pitLane, mesh: { conformSurfaces: true }, pitboxes: undefined };
}

console.warn = (...args: unknown[]) => {
  if (typeof args[0] === "string" && (args[0].includes("Ignoring primitive type .extras") || args[0].includes("no mesh url"))) return;
  quiet(...args);
};

async function load(glb: Buffer): Promise<THREE.Group> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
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

/** FNV-1a over the numbers' 32-bit patterns */
function hashFloats(a: ArrayLike<number>): string {
  const f = Float32Array.from(a);
  const u = new Uint32Array(f.buffer);
  let h = 0x811c9dc5;
  for (const v of u) {
    h = (h ^ v) >>> 0;
    h = Math.imul(h, 0x01000193) >>> 0;
  }
  return h.toString(16);
}

/** The colliders `trackColliders` builds for this root, what it added on the way, and their answers around the lane */
function collidersOf(root: THREE.Object3D, places: number) {
  const added: { name: string; userData: Record<string, unknown>; count: number; hash: string; positions?: number[] }[] = [];
  const own = root.add.bind(root);
  const bridges = new Map<object, Float32Array>();
  root.add = ((...objects: THREE.Object3D[]) => {
    // Several at once are added one by one, through this again
    for (const o of objects.length === 1 ? objects : []) {
      const p = ((o as THREE.Mesh).geometry.getAttribute("position").array as Float32Array);
      const entry = { name: o.name, userData: o.userData, count: p.length / 9, hash: hashFloats(p), ...(process.env.FULL ? { positions: Array.from(p) } : {}) };
      added.push(entry);
      bridges.set(entry, p);
    }
    return own(...objects);
  }) as typeof root.add;
  const { ground, walls } = trackColliders(root);
  const track = getActiveTrackData(1200);
  const lane = track.pitLane;
  const hit = createGroundHit();
  const answers: unknown[] = [];
  if (ground && lane) {
    for (let i = 0; i < places; i++) {
      const m = within(-30, lane.lengthM + 30);
      const p = lane.pointAt(m);
      const o = within(-25, 30) * (rnd() < 0.5 ? 1 : -1);
      const x = p.x - p.tz * o;
      const z = p.z + p.tx * o;
      const probe = rnd() < 0.8 ? p.y + 5 : p.y + within(-1, 0.5);
      const found = ground.query(x, z, probe, hit);
      answers.push(found ? [x, z, probe, hit.height, hit.surface, hit.source, hit.nx, hit.ny, hit.nz, hit.grip] : [x, z, probe]);
    }
  }
  // And on the bridge, where it is the ground
  if (ground)
    for (const a of added.filter((m) => m.name === "Track_Surface_Pitlane_Bridge")) {
      const mesh = root.getObjectByName(a.name) as THREE.Mesh | undefined;
      const p = (mesh?.geometry.getAttribute("position").array ?? bridges.get(a)) as Float32Array | undefined;
      for (let t = 0; p && t * 9 < p.length && t < 200; t++) {
        const x = (p[t * 9] + p[t * 9 + 3] + p[t * 9 + 6]) / 3;
        const z = (p[t * 9 + 2] + p[t * 9 + 5] + p[t * 9 + 8]) / 3;
        const probe = (p[t * 9 + 1] + p[t * 9 + 4] + p[t * 9 + 7]) / 3 + 3;
        const found = ground.query(x, z, probe, hit);
        answers.push(found ? [x, z, probe, hit.height, hit.surface, hit.source, hit.nx, hit.ny, hit.nz, hit.grip] : [x, z, probe]);
      }
    }
  const segments = Array.from(walls.segments);
  console.error(`${added.map((a) => `${a.name} ${a.count}`).join(", ") || "nothing added"}; ${segments.length / 6} wall faces`);
  return { added, segments, answers };
}

void (async () => {
  if (process.env.MODEL) {
    const circuit = path.resolve(process.env.CIRCUIT ?? "");
    const file = path.resolve(process.env.MODEL);
    setActiveTrack("own", JSON.parse(readFileSync(circuit, "utf8")) as RawTrackJson);
    const root = await load(readFileSync(file));
    process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/pit-road-reference.ts", circuits: [{ circuitFile: circuit, file, ...collidersOf(root, 6000) }] })}\n`);
    return;
  }
  const base = JSON.parse(readFileSync(PAD, "utf8")) as RawTrackJson & { metadata: Record<string, unknown>; pitLane?: unknown };
  setActiveTrack("test_pad", base);
  const track = getActiveTrackData(1200);
  mkdirSync("native/tests/pit_models", { recursive: true });
  const circuits: unknown[] = [];
  for (let k = 0; k < 12; k++) {
    const made = k < 10 ? madeCircuit(track, k) : drivableCircuit(track, k === 10 ? 1 : -1);
    const glb = glbOf(made.nodes, [{ name: "plain" }, { name: "glass", alphaMode: "BLEND", pbrMetallicRoughness: { baseColorFactor: [1, 1, 1, 0.3] } }]);
    const file = `native/tests/pit_models/model_${k}.glb`;
    writeFileSync(file, glb);
    const raw = JSON.parse(JSON.stringify(base));
    raw.pitLane = made.pitLane;
    raw.metadata.mesh = made.mesh;
    if (made.pitboxes !== undefined) raw.metadata.pitboxes = made.pitboxes;
    setActiveTrack(`pit_${k}`, raw);
    const root = await load(glb);
    console.error(`${file}: ${glb.length} bytes`);
    circuits.push({ file, pitLane: made.pitLane, mesh: made.mesh, ...(made.pitboxes !== undefined ? { pitboxes: made.pitboxes } : {}), ...collidersOf(root, 3000) });
  }
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/pit-road-reference.ts", circuits })}\n`);
})();
