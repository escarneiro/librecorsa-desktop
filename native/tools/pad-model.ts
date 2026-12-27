/**
 * A made-up converted model of the Test Pad, for drives on a circuit's own ground (tools/driven-car-reference.ts and
 * tests/driven_car_test.cpp): laid along the pad's samples as the AC porter lays a circuit, in the nodes it writes
 * (`Track_Collider_Road`, `Track_Surface_Road`, `_Kerb`, `_Runoff`, `_Gravel`, `_Grass`), each with its tags. Its ground
 * is not the samples': the road rolls a little, the collider is coarse and off by a few centimetres, the kerbs stand
 * where the samples have them, the run-off sits lower, a gravel trap lies along one stretch, the grass is bumpy. The
 * circuit asks for its surfaces to be fitted (`conformSurfaces`).
 *
 * From the repository's root:
 *   npx tsx native/tools/pad-model.ts native/tests/pad_model.glb
 */
import { readFileSync, writeFileSync } from "node:fs";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";

const raw = JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8"));
setActiveTrack("test_pad", raw as RawTrackJson);
const track = getActiveTrackData();
const length = track.totalLengthM;

interface Shape {
  position: number[];
  uv: number[];
  triangles: number[];
}

/**
 * A band along the whole lap, `near` to `far` m off the centre line (negative: to the left of it), every `step` m,
 * `across` columns; `height` lifts each point, by its distance along the lap and off the centre. Where `kept` says no,
 * the row's faces are left out.
 */
function band(
  near: (s: number, half: number) => number,
  far: (s: number, half: number) => number,
  step: number,
  across: number,
  height: (s: number, off: number) => number,
  kept: (s: number) => boolean = () => true,
  columns?: (half: number) => number[]
): Shape {
  const out: Shape = { position: [], uv: [], triangles: [] };
  const rows = Math.round(length / step);
  for (let r = 0; r <= rows; r++) {
    const s = (r * length) / rows;
    const q = track.getSampleAtDistance(r === rows ? 0 : s);
    const bl = Math.hypot(q.binormal.x, q.binormal.z) || 1;
    const half = q.width / 2;
    for (let k = 0; k <= across; k++) {
      const off = columns ? columns(half)[k] : near(s, half) + ((far(s, half) - near(s, half)) * k) / across;
      out.position.push(q.position.x + (q.binormal.x / bl) * off, q.position.y + height(s, off), q.position.z + (q.binormal.z / bl) * off);
      out.uv.push(s / 6, k / across);
    }
  }
  for (let r = 0; r < rows; r++) {
    if (!kept((r * length) / rows)) continue;
    for (let k = 0; k < across; k++) {
      const a = r * (across + 1) + k;
      const b = a + 1;
      const d = a + across + 1;
      const e = d + 1;
      out.triangles.push(a, d, e, a, e, b);
    }
  }
  return out;
}

/** How far inside the circuit's width the ground on the left ends (m; 0: it doesn't), no collider nor surface past it:
 * 1 m along one stretch, 0.3 m along another */
const inset = (s: number) => (s > 1000 && s < 1100 ? 1 : s > 1150 && s < 1190 ? 0.3 : 0);
const short = (s: number) => inset(s) > 0;
const notShort = (side: 1 | -1) => (s: number) => !(side < 0 && short(s));
/** Where a kerb stands up as a lip: on the right 7.5 cm over the road rising to 12.5 cm, and from halfway starting
 * 1.5 m inside the width; on the left 14 cm, between kerbs that don't */
const tall = (side: 1 | -1) => (s: number) => (side > 0 ? s > 1500 && s < 1550 : s > 822 && s < 828);
const kerbTop = (side: 1 | -1) => (s: number) => 0.025 + (!tall(side)(s) ? 0 : side > 0 ? 0.05 + 0.001 * (s - 1500) : 0.115);
/** Where the right kerb starts past the width: asphalt runs 0.5 m past it first */
const roadPast = (s: number) => s > 660 && s < 710;
/** Where the left kerb runs 3.5 m past the width, beyond the farthest look for one, climbing 18 cm a metre past it:
 * 0.63 m over the road at its end */
const wideKerb = (s: number) => s > 405 && s < 450;
const kerbFrom = (side: 1 | -1) => (s: number) => (side > 0 && roadPast(s) ? 0.5 : tall(side)(s) && s > 1525 ? -1.5 : -0.3);
const kerbTo = (side: 1 | -1) => (s: number) => (side < 0 && wideKerb(s) ? 3.5 : 0.9);
const roll = (s: number, off: number) => 0.015 * Math.sin(s / 9) + 0.01 * Math.cos(off * 1.3);
const kerbed = (side: 1 | -1) => (s: number) => {
  const q = track.getSampleAtDistance(s);
  return side > 0 ? !!q.kerbRight : !!q.kerbLeft;
};
const nodes: { name: string; extras: Record<string, unknown>; shape: Shape; material?: number; drawn?: boolean }[] = [
  // Coarse, a few centimetres off the road, and as narrow as the road where the left side is short
  {
    name: "Track_Collider_Road",
    extras: { collider: "road", hidden: true },
    shape: band((s, h) => (short(s) ? inset(s) - h : -h - 1.6), (_, h) => h + 1.6, 6, 2, (s) => 0.03 * Math.sin(s / 40)),
  },
  { name: "Track_Surface_Road", extras: { surface: "road", grip: 1, hidden: true }, shape: band((s, h) => (short(s) ? inset(s) - h : -h), (s, h) => h + (roadPast(s) ? 0.5 : 0), 3, 4, roll) },
];
/** Both sides in one mesh, as the porter writes each surface */
function merged(...shapes: Shape[]): Shape {
  const out: Shape = { position: [], uv: [], triangles: [] };
  for (const shape of shapes) {
    const first = out.position.length / 3;
    out.position.push(...shape.position);
    out.uv.push(...shape.uv);
    out.triangles.push(...shape.triangles.map((t) => t + first));
  }
  return out;
}
const bothSides = (make: (side: 1 | -1) => Shape) => merged(make(-1), make(1));
nodes.push({
  name: "Track_Surface_Kerb",
  extras: { surface: "kerb", uvScaleM: 6, hidden: true },
  shape: bothSides((side) =>
      band(
        (s, h) => side * (h + kerbFrom(side)(s)),
        (s, h) => side * (h + kerbTo(side)(s)),
        1.5,
        side < 0 ? 8 : 2,
        (s, off) => roll(s, off) + kerbTop(side)(s) + (side < 0 && wideKerb(s) ? 0.18 * Math.max(0, -off - track.getSampleAtDistance(s).width / 2) : 0),
        (s) => kerbed(side)(s) && notShort(side)(s)
      )
  ),
});
nodes.push({
  name: "Track_Surface_Runoff",
  extras: { surface: "runoff", hidden: true },
  shape: bothSides((side) => band((_, h) => side * h, (_, h) => side * (h + 3), 3, 2, (s, off) => roll(s, off) - 0.04, notShort(side))),
});
nodes.push({
  name: "Track_Surface_Gravel",
  extras: { surface: "gravel", hidden: true },
  shape: bothSides((side) =>
    band((_, h) => side * (h + 3), (_, h) => side * (h + 9), 3, 2, (s) => -0.08 + 0.02 * Math.sin(s / 3), (s) => (side > 0 ? s > 700 && s < 1000 : s > 1500 && s < 1700))
  ),
});
nodes.push({
  name: "Track_Surface_Grass",
  extras: { surface: "grass", hidden: true },
  shape: bothSides((side) => band((_, h) => side * (h + 3), (_, h) => side * (h + 25), 4, 4, (s, off) => -0.1 + 0.05 * Math.sin(s / 2.3 + off), notShort(side))),
});

// ---- Barriers (step 6.3): two wall colliders, as the porter writes them, and a rail drawn for the eye that the circuit
// names among its `barrierMeshes` (driven-car-reference.ts)
/**
 * An upright strip `off` m off the centre line from `from` to `to` m round the lap, every `step` m, `low` to `high` m
 * over the road; `facing` +1 turns its faces' fronts (their winding) to the right of the lap, -1 to the left
 */
function upright(off: (s: number, half: number) => number, from: number, to: number, step: number, low: number, high: number, facing: 1 | -1): Shape {
  const out: Shape = { position: [], uv: [], triangles: [] };
  const rows = Math.max(1, Math.round((to - from) / step));
  for (let r = 0; r <= rows; r++) {
    const s = from + ((to - from) * r) / rows;
    const q = track.getSampleAtDistance(s);
    const bl = Math.hypot(q.binormal.x, q.binormal.z) || 1;
    const o = off(s, q.width / 2);
    for (const y of [low, high]) {
      out.position.push(q.position.x + (q.binormal.x / bl) * o, q.position.y + y, q.position.z + (q.binormal.z / bl) * o);
      out.uv.push(s / 6, y);
    }
  }
  for (let r = 0; r < rows; r++) {
    const [a, b, d, e] = [2 * r, 2 * r + 1, 2 * r + 2, 2 * r + 3];
    out.triangles.push(...(facing > 0 ? [a, d, e, a, e, b] : [a, e, d, a, b, e]));
  }
  return out;
}
nodes.push({ name: "Track_Collider_Wall_Right", extras: { collider: "wall", hidden: true }, shape: upright((_, h) => h + 8, 80, 620, 4, -0.5, 1.2, 1) });
nodes.push({ name: "Track_Collider_Wall_Left", extras: { collider: "wall", hidden: true }, shape: upright((_, h) => -(h + 6.5), 1640, 1780, 5, -0.5, 1.2, 1) });

// ---- What is drawn (`Track_Model`), a few centimetres off the ground, for `fitVisualRoad`: the asphalt in the road's
// material (in triangles 12 m and 5 m long along two stretches, drawn 30 cm low along another), paint lines on it (7.5 cm
// over the coarse asphalt along part of it), a groove in the asphalt's material, arrows whose depth offset isn't a
// number, decals by the start, over the tall kerb and astride the fit's window, terrain beside the road
const MATERIALS = [
  { name: "plain" },
  { name: "asph" },
  { name: "lines", extras: { depthOffset: 1 } },
  { name: "terrain" },
  { name: "decal-paint" },
  { name: "arrows", extras: { depthOffset: "2" } },
];
const coarse = (s: number) => s > 1200 && s < 1400;
const mid = (s: number) => s > 1400 && s < 1480;
const sunk = (s: number) => s > 400 && s < 500;
nodes.push(
  { name: "Road_Asphalt", extras: {}, material: 1, drawn: true, shape: band((_, h) => -h, (_, h) => h, 2, 7, (s, off) => roll(s, off) + 0.05 + 0.02 * Math.sin(off) - (sunk(s) ? 0.3 : 0), (s) => !coarse(s) && !mid(s)) },
  { name: "Road_Asphalt_Coarse", extras: {}, material: 1, drawn: true, shape: band((_, h) => -h, (_, h) => h, 12, 2, (s, off) => roll(s, off) + 0.04, coarse) },
  { name: "Road_Asphalt_Mid", extras: {}, material: 1, drawn: true, shape: band((_, h) => -h, (_, h) => h, 4.5, 4, (s, off) => roll(s, off) + 0.045, mid) },
  { name: "Road_Lines", extras: {}, material: 2, drawn: true, shape: bothSides((side) => band((_, h) => side * (h - 0.4), (_, h) => side * (h - 0.25), 1.5, 1, (s, off) => roll(s, off) + 0.055 + (sunk(s) ? 0.15 : 0) + (s > 1300 && s < 1400 ? 0.06 : 0))) },
  { name: "Road_Groove", extras: { groove: true }, material: 1, drawn: true, shape: band(() => -1, () => 1, 2, 2, (s, off) => roll(s, off) + 0.045, (s) => s > 600 && s < 650) },
  { name: "Road_Arrows", extras: {}, material: 5, drawn: true, shape: band(() => -2, () => 2, 1, 2, (s, off) => roll(s, off) + 0.06, (s) => s > 1220 && s < 1280) },
  { name: "Kerb_Decal", extras: { decal: true }, material: 4, drawn: true, shape: band((_, h) => h - 0.2, (_, h) => h + 0.6, 1, 2, (s, off) => roll(s, off) + kerbTop(1)(s) + 0.2, (s) => s > 1505 && s < 1545) },
  { name: "Window_Decal", extras: { decal: true }, material: 4, drawn: true, shape: band(() => -5, () => 5, 2, 10, (s, off) => roll(s, off) + 0.3 + 0.004 * off, (s) => s > 200 && s < 260) },
  { name: "Terrain", extras: {}, material: 3, drawn: true, shape: bothSides((side) => band((_, h) => side * h, (_, h) => side * (h + 6), 2, 6, (s, off) => roll(s, off) - 0.03)) },
  // The drawn rail, 4.5 m right of the road: its front faces the road, its back faces away, its top and its 15 cm end
  // caps are no walls; a second stretch, as an exported part of it, on the left
  {
    name: "Pad_Armco",
    extras: {},
    material: 0,
    drawn: true,
    shape: merged(
      upright((_, h) => h + 4.5, 1000, 1300, 4, 0.3, 1.0, -1),
      upright((_, h) => h + 4.65, 1000, 1300, 4, 0.3, 1.0, 1),
      band((_, h) => h + 4.5, (_, h) => h + 4.65, 4, 1, () => 1.0, (s) => s > 1000 && s < 1300),
      ...[1000, 1300].map((s) => upright((_, h) => h + 4.5 + (s > 1100 ? 0.15 : 0), s, s + 0.15, 0.15, 0.3, 1.0, 1))
    ),
  },
  { name: "Pad_Armco_chunk0", extras: {}, material: 0, drawn: true, shape: upright((_, h) => -(h + 4), 300, 500, 5, 0.2, 0.9, 1) },
  { name: "Start_Decal", extras: { decal: true }, material: 4, drawn: true, shape: band(() => -3, () => 3, 2, 3, (s, off) => roll(s, off) + 0.08, (s) => s > 1740 && s < 1790) }
);

// ---- As a GLB: the colliders and surfaces at the top, the drawn meshes under `Track_Model`, one mesh each
const json: Record<string, unknown> = { asset: { version: "2.0" }, materials: MATERIALS };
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
const floats = (values: number[], type: string) => {
  const f = Float32Array.from(values);
  const accessor: Record<string, unknown> = { bufferView: view(Buffer.from(f.buffer)), componentType: 5126, count: values.length / (type === "VEC3" ? 3 : 2), type };
  if (type === "VEC3") {
    const min = [Infinity, Infinity, Infinity];
    const max = [-Infinity, -Infinity, -Infinity];
    f.forEach((v, i) => {
      min[i % 3] = Math.min(min[i % 3], v);
      max[i % 3] = Math.max(max[i % 3], v);
    });
    Object.assign(accessor, { min, max });
  }
  accessors.push(accessor);
  return accessors.length - 1;
};
const meshes = nodes.map(({ name, shape, material }) => ({
  name,
  primitives: [{
    attributes: {
      POSITION: floats(shape.position, "VEC3"),
      NORMAL: floats(shape.position.map((_, k) => (k % 3 === 1 ? 1 : 0)), "VEC3"),
      TEXCOORD_0: floats(shape.uv, "VEC2"),
    },
    indices: (accessors.push({ bufferView: view(Buffer.from(Uint32Array.from(shape.triangles).buffer)), componentType: 5125, count: shape.triangles.length, type: "SCALAR" }), accessors.length - 1),
    material: material ?? 0,
  }],
}));
// A patch on the road kept as Three.js keeps a compressed model's positions: 16-bit whole numbers for fractions of the
// node's scale (KHR_mesh_quantization), 4 to a vertex; and a second mesh drawing the same numbers, which Three.js
// gives one geometry, 0.5 m higher
const patch = band((_, h) => -h + 1, (_, h) => h - 1, 2, 5, (s, off) => roll(s, off) + 0.05, (s) => s > 100 && s < 260);
const low = [0, 1, 2].map((c) => Math.min(...patch.position.filter((_, k) => k % 3 === c)));
const high = [0, 1, 2].map((c) => Math.max(...patch.position.filter((_, k) => k % 3 === c)));
const centre = low.map((l, c) => (l + high[c]) / 2);
const reach = Math.max(...high.map((h, c) => h - centre[c])) * 1.01;
const whole = new Int16Array((patch.position.length / 3) * 4);
patch.position.forEach((v, k) => (whole[Math.floor(k / 3) * 4 + (k % 3)] = Math.round(((v - centre[k % 3]) / reach) * 32767)));
const patchView = view(Buffer.from(whole.buffer));
(bufferViews[patchView] as Record<string, unknown>).byteStride = 8;
accessors.push({ bufferView: patchView, componentType: 5122, normalized: true, count: whole.length / 4, type: "VEC3", min: [-1, -1, -1], max: [1, 1, 1] });
const patchPrimitive = {
  attributes: {
    POSITION: accessors.length - 1,
    NORMAL: floats(patch.position.map((_, k) => (k % 3 === 1 ? 1 : 0)), "VEC3"),
    TEXCOORD_0: floats(patch.uv, "VEC2"),
  },
  indices: (accessors.push({ bufferView: view(Buffer.from(Uint32Array.from(patch.triangles).buffer)), componentType: 5125, count: patch.triangles.length, type: "SCALAR" }), accessors.length - 1),
  material: 4,
};
meshes.push({ name: "Road_Patch", primitives: [patchPrimitive] }, { name: "Road_Patch_Copy", primitives: [{ ...patchPrimitive }] });
json.extensionsUsed = ["KHR_mesh_quantization"];
json.meshes = meshes;
const drawn = nodes.flatMap((n, i) => (n.drawn ? [i] : []));
const scale = [reach, reach, reach];
json.nodes = [
  ...nodes.map(({ name, extras }, i) => ({ name, mesh: i, extras })),
  { name: "Track_Model", children: [...drawn, nodes.length + 1, nodes.length + 2] },
  { name: "Road_Patch", mesh: nodes.length, translation: centre, scale },
  { name: "Road_Patch_Copy", mesh: nodes.length + 1, translation: [centre[0], centre[1] + 0.5, centre[2]], scale },
];
json.scenes = [{ nodes: [...nodes.flatMap((n, i) => (n.drawn ? [] : [i])), nodes.length] }];
json.scene = 0;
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
const out = process.argv[2] ?? "native/tests/pad_model.glb";
writeFileSync(out, Buffer.concat([header, chunk(0x4e4f534a, text), chunk(0x004e4942, bin)]));
console.error(`${out}: ${nodes.length} nodes, ${size} bytes of triangles, the lap ${length.toFixed(0)} m`);
