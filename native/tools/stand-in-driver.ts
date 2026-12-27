/**
 * The web version's stand-in driver, for cars whose model has none: the helmet (src/lib/render/driver-helmet.ts) and the
 * figure under it (driver-figure.ts), in the colours they have there, as a glTF model for content/stand_in_driver.
 * The visor's coloured film isn't in it.
 *
 * From the repository's root:
 *   npx tsx native/tools/stand-in-driver.ts > native/content/cars/stand-in-driver.glb
 */
import * as THREE from "three";
import { mergeVertices } from "three/examples/jsm/utils/BufferGeometryUtils.js";
import { createDriverFigure } from "../../src/lib/render/driver-figure";
import { createDriverHelmet } from "../../src/lib/render/driver-helmet";

const chunks: Buffer[] = [];
let length = 0;
const bufferViews: unknown[] = [];
const accessors: unknown[] = [];
const materials: { name: string }[] = [];
const meshes: unknown[] = [];
const nodes: unknown[] = [];

function accessor(data: Float32Array | Uint16Array, type: "VEC3" | "SCALAR"): number {
  const bytes = Buffer.from(data.buffer, data.byteOffset, data.byteLength);
  bufferViews.push({ buffer: 0, byteOffset: length, byteLength: bytes.length });
  const padded = Buffer.concat([bytes, Buffer.alloc((4 - (bytes.length % 4)) % 4)]);
  chunks.push(padded);
  length += padded.length;
  const per = type === "VEC3" ? 3 : 1;
  const all = Array.from(data);
  const bounds = type === "VEC3" ? { min: [0, 1, 2].map((c) => Math.min(...all.filter((_, i) => i % 3 === c))), max: [0, 1, 2].map((c) => Math.max(...all.filter((_, i) => i % 3 === c))) } : {};
  return accessors.push({ bufferView: bufferViews.length - 1, componentType: type === "VEC3" ? 5126 : 5123, count: data.length / per, type, ...bounds }) - 1;
}

interface Look {
  colour: THREE.Color;
  roughness: number;
  metalness: number;
  clearcoat?: number;
  clearcoatRoughness?: number;
}
function materialOf(name: string, look: Look): number {
  const known = materials.findIndex((m) => m.name === name);
  if (known >= 0) return known;
  const coat = look.clearcoat ? { extensions: { KHR_materials_clearcoat: { clearcoatFactor: look.clearcoat, clearcoatRoughnessFactor: look.clearcoatRoughness } } } : {};
  return materials.push({ name, pbrMetallicRoughness: { baseColorFactor: [...look.colour.toArray(), 1], metallicFactor: look.metalness, roughnessFactor: look.roughness }, ...coat } as never) - 1;
}

/** @param materialAt of each run of corners: where it starts, how many, and what it is made of */
function add(name: string, from: THREE.BufferGeometry, runs: { start: number; count: number; material: number }[]) {
  const plain = from.clone();
  for (const other of Object.keys(plain.attributes)) if (other !== "position" && other !== "normal") plain.deleteAttribute(other);
  const primitives = runs.map((run) => {
    const corners = plain.index ? Array.from(plain.index.array).slice(run.start, run.start + run.count) : Array.from({ length: run.count }, (_, i) => run.start + i);
    const own = new THREE.BufferGeometry();
    for (const what of ["position", "normal"]) {
      const a = plain.getAttribute(what);
      own.setAttribute(what, new THREE.Float32BufferAttribute(corners.flatMap((i) => [a.getX(i), a.getY(i), a.getZ(i)]), 3));
    }
    const welded = mergeVertices(own, 1e-6);
    return { attributes: { POSITION: accessor(welded.getAttribute("position").array as Float32Array, "VEC3"), NORMAL: accessor(welded.getAttribute("normal").array as Float32Array, "VEC3") }, indices: accessor(new Uint16Array(welded.index!.array), "SCALAR"), material: run.material };
  });
  nodes.push({ name, mesh: meshes.push({ name, primitives }) - 1 });
}

// The helmet: one mesh there, each part's colour and finish on its own texel of the strips
const shell = createDriverHelmet().group.children[0] as THREE.Mesh;
{
  const m = shell.material as THREE.MeshPhysicalMaterial;
  const uv = shell.geometry.getAttribute("uv");
  const index = Array.from(shell.geometry.index!.array);
  const bytes = (t: THREE.Texture, part: number) => Array.from((t.image as { data: Uint8Array }).data.slice(part * 4, part * 4 + 4));
  const names = ["HELMET_PRIMARY", "HELMET_ACCENT", "HELMET_SECONDARY", "HELMET_VISOR", "HELMET_COLLAR"];
  const runs = names.map((name, part) => {
    const inside = index.flatMap((v, k) => (Math.floor(uv.getX(v) * names.length) === part ? [k] : []));
    if (inside.at(-1)! - inside[0] + 1 !== inside.length) throw new Error(`${name} isn't in one piece`);
    const [r, g, b] = bytes(m.map!, part);
    const [clearcoat, roughness, metalness] = bytes(m.roughnessMap!, part).map((x) => x / 255);
    const look = { colour: new THREE.Color().setRGB(r / 255, g / 255, b / 255, THREE.SRGBColorSpace), roughness, metalness, clearcoat, clearcoatRoughness: bytes(m.clearcoatRoughnessMap!, part)[1] / 255 };
    return { start: inside[0], count: inside.length, material: materialOf(name, look) };
  });
  add("DRIVER_HELMET", shell.geometry, runs);
}

const wheel = new THREE.Object3D();
const body = new THREE.Object3D();
body.add(wheel);
const SUIT = ["SUIT", "SUIT_TRIM", "GLOVES"];
const seen: THREE.Material[] = [];
for (const mesh of createDriverFigure({ helmet: new THREE.Vector3(), wheel, frame: body }).group.children as THREE.Mesh[]) {
  const of = [mesh.material].flat() as THREE.MeshStandardMaterial[];
  for (const m of of) if (!seen.includes(m)) seen.push(m);
  const corners = mesh.geometry.index?.count ?? mesh.geometry.getAttribute("position").count;
  const groups = of.length > 1 ? mesh.geometry.groups : [{ start: 0, count: corners, materialIndex: 0 }];
  add(mesh.name, mesh.geometry, groups.map((g) => {
    const m = of[g.materialIndex!];
    return { start: g.start, count: g.count, material: materialOf(SUIT[seen.indexOf(m)], { colour: m.color, roughness: m.roughness, metalness: m.metalness }) };
  }));
}

const pad = (b: Buffer, by: number) => Buffer.concat([b, Buffer.alloc((4 - (b.length % 4)) % 4, by)]);
const text = pad(Buffer.from(JSON.stringify({ asset: { version: "2.0" }, extensionsUsed: ["KHR_materials_clearcoat"], scene: 0, scenes: [{ nodes: nodes.map((_, i) => i) }], nodes, meshes, materials, accessors, bufferViews, buffers: [{ byteLength: length }] })), 0x20);
const head = (n: number, tag: string) => {
  const b = Buffer.alloc(8);
  b.writeUInt32LE(n, 0);
  b.write(tag, 4, "latin1");
  return b;
};
const glb = Buffer.concat([Buffer.alloc(12), head(text.length, "JSON"), text, head(length, "BIN\0"), ...chunks]);
glb.write("glTF");
glb.writeUInt32LE(2, 4);
glb.writeUInt32LE(glb.length, 8);
process.stdout.write(glb);
