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
  kept: (s: number) => boolean = () => true
): Shape {
  const out: Shape = { position: [], uv: [], triangles: [] };
  const rows = Math.round(length / step);
  for (let r = 0; r <= rows; r++) {
    const s = (r * length) / rows;
    const q = track.getSampleAtDistance(r === rows ? 0 : s);
    const bl = Math.hypot(q.binormal.x, q.binormal.z) || 1;
    const half = q.width / 2;
    for (let k = 0; k <= across; k++) {
      const off = near(s, half) + ((far(s, half) - near(s, half)) * k) / across;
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

const roll = (s: number, off: number) => 0.015 * Math.sin(s / 9) + 0.01 * Math.cos(off * 1.3);
const kerbed = (side: 1 | -1) => (s: number) => {
  const q = track.getSampleAtDistance(s);
  return side > 0 ? !!q.kerbRight : !!q.kerbLeft;
};
const nodes: { name: string; extras: Record<string, unknown>; shape: Shape }[] = [
  { name: "Track_Collider_Road", extras: { collider: "road", hidden: true }, shape: band((_, h) => -h - 1.6, (_, h) => h + 1.6, 6, 2, (s) => 0.03 * Math.sin(s / 40)) },
  { name: "Track_Surface_Road", extras: { surface: "road", grip: 1, hidden: true }, shape: band((_, h) => -h, (_, h) => h, 3, 4, roll) },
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
  shape: bothSides((side) => band((_, h) => side * (h - 0.3), (_, h) => side * (h + 0.9), 1.5, 2, (s, off) => roll(s, off) + 0.025, kerbed(side))),
});
nodes.push({
  name: "Track_Surface_Runoff",
  extras: { surface: "runoff", hidden: true },
  shape: bothSides((side) => band((_, h) => side * h, (_, h) => side * (h + 3), 3, 2, (s, off) => roll(s, off) - 0.04)),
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
  shape: bothSides((side) => band((_, h) => side * (h + 3), (_, h) => side * (h + 25), 4, 4, (s, off) => -0.1 + 0.05 * Math.sin(s / 2.3 + off))),
});

// ---- As a GLB, every node at the top, one mesh each
const json: Record<string, unknown> = { asset: { version: "2.0" }, materials: [{ name: "plain" }] };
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
const meshes = nodes.map(({ name, shape }) => ({
  name,
  primitives: [{
    attributes: {
      POSITION: floats(shape.position, "VEC3"),
      NORMAL: floats(shape.position.map((_, k) => (k % 3 === 1 ? 1 : 0)), "VEC3"),
      TEXCOORD_0: floats(shape.uv, "VEC2"),
    },
    indices: (accessors.push({ bufferView: view(Buffer.from(Uint32Array.from(shape.triangles).buffer)), componentType: 5125, count: shape.triangles.length, type: "SCALAR" }), accessors.length - 1),
    material: 0,
  }],
}));
json.meshes = meshes;
json.nodes = nodes.map(({ name, extras }, i) => ({ name, mesh: i, extras }));
json.scenes = [{ nodes: nodes.map((_, i) => i) }];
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
