/**
 * What the web version puts on a mod car for each of its liveries, for `tests/car_livery_test.cpp` to compare
 * `content/car_livery` with. From the repository's root:
 *
 *   npx tsx native/tools/livery-reference.ts > native/tests/car_livery_reference.json
 *
 * Three parts, each by the web's own code:
 * - `packages`: made-up packages' cars, and which livery each kept choice gives: `modCarDefinition`, `carSkin`,
 *   `carSkinThumbUrl` and `portedSkinFor`.
 * - `cars`: made-up models read by Three.js, the materials `collectSkinSlots` finds, and what `applySkin` (cut out of
 *   ported-car-model.ts, as it is inside another function) puts on them for liveries worn one after another. Its
 *   textures are the files' names here; some are missing. One thing isn't copied: with a missing file the web leaves
 *   what the last livery put there, though it says that the model's paint stays; so each livery here goes on a car
 *   that wears its own paint.
 * - `kept`: what car-skins.ts's `load` takes of made-up saved choices.
 *
 * `MODEL=car.glb` instead of the made-up models, for a car of one's own (never to be committed); read by the test with
 * `LCD_LIVERY_REFERENCE=file`.
 */
import { readFileSync } from "node:fs";
import { transformSync } from "esbuild";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { carSkin, carSkinThumbUrl, portedSkinFor } from "../../src/lib/cars/car-registry";
import { modDefinitions, registerModContent } from "../../src/lib/mods/mod-content";
import { parseModContentId, validateModManifest, type ModManifest } from "../../src/lib/mods/mod-manifest";
import { collectSkinSlots, portedCarRoot } from "../../src/lib/ported-car-model";

let seed = 20261224;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const chance = (p: number) => random() < p;
const pick = <T>(of: readonly T[]): T => of[Math.floor(random() * of.length)];
type Json = Record<string, unknown>;

const source = (file: string) => readFileSync(new URL(`../../${file}`, import.meta.url), "utf8");
function cutBetween(text: string, from: string, to: string): string {
  const start = text.indexOf(from);
  const end = text.indexOf(to, start + from.length);
  if (start < 0 || end < 0 || text.indexOf(from, start + 1) >= 0) throw new Error(`can't find "${from}" … "${to}" once`);
  return text.slice(start, end);
}
const js = (code: string) => transformSync(code, { loader: "ts" }).code;

// --- Which livery a car wears ---

const FILES = ["paint.png", "glass.png", "rims.jpg", "plate.webp"];
const hex = () => `#${Math.floor(random() * 0xffffff).toString(16).padStart(6, "0")}`;

function packages(): Json[] {
  const out: Json[] = [];
  for (let p = 0; p < 12; p++) {
    const cars = Array.from({ length: 1 + Math.floor(random() * 3) }, (_, c) => ({
      id: `car-${c}`, title: `Car ${c}`, sub: "Made up", badge: "MU", classId: "road", year: 1990,
      model: pick([`cars/car-${c}/car.glb`, "car.glb", `a/b/c/car-${c}.glb`]),
      physics: "vw-scirocco-gtx",
      sound: { car: "vw-scirocco-gtx" },
      ...(c === 0 && p % 4 === 3 ? {} : {
        skins: Array.from({ length: 1 + Math.floor(random() * 5) }, (_, s) => ({
          id: `skin_${c}_${s}`, name: `Skin ${s}`, swatch: Array.from({ length: pick([2, 3]) }, hex),
          ...(chance(0.4) ? { dir: pick([`liveries/${c}/${s}`, `liveries/${c}/${s}`, "one"]) } : {}),
          ...(chance(0.6) ? { files: FILES.filter(() => chance(0.6)) } : {}),
          ...(chance(0.4) ? { variant: pick(["base", "wide", "night"]) } : {}),
        })),
      }),
    }));
    const manifest = {
      format: 1, id: `author.pack${p}`, name: `Pack ${p}`, version: "1.0.0", license: "CC0-1.0",
      credit: { author: "Nobody", source: "made up", url: "https://example.org", license: "CC0-1.0", licenseUrl: "https://example.org" },
      cars,
    };
    const checked = validateModManifest(manifest, modDefinitions());
    if (!("manifest" in checked) || !checked.manifest) throw new Error(`a made-up package is refused: ${JSON.stringify(checked)}`);
    out.push({ manifest: JSON.stringify(manifest), checked: checked.manifest });
  }
  return out;
}

function choices(all: Json[]): Json[] {
  registerModContent(all.map((p) => {
    const manifest = p.checked as ModManifest;
    return { manifest, origin: { packageId: manifest.id, packageName: manifest.name, version: manifest.version } };
  }));
  return all.map((p) => {
    const m = p.checked as { id: string; cars: { id: string; skins?: { id: string }[] }[] };
    const answers: Json[] = [];
    for (const c of m.cars) {
      const car = `mod:${m.id}/${c.id}` as never;
      const ids = (c.skins ?? []).map((s) => `mod:${m.id}/${s.id}`);
      for (const kept of [null, ...ids, `mod:${m.id}/nothing`, `mod:other.pack/${c.skins?.[0]?.id ?? "x"}`]) {
        const worn = carSkin(car, kept);
        const ported = portedSkinFor(car, worn);
        answers.push({
          car, kept, worn: worn?.id ?? null,
          picture: worn ? carSkinThumbUrl(car, worn.id) : null,
          livery: ported ? { folder: ported.baseUrl, files: ported.files ?? null, variant: ported.variant ?? null } : null,
        });
      }
    }
    return { manifest: p.manifest, answers };
  });
}

// --- What a livery changes on the model ---

const NAMES = ["paint", "glass", "rims", "plate", "trim", "black"];

/** A made-up car: named materials (twice, unlit, without a texture), variant parts, extras in one place or another */
function madeUpCar(variant: number): Buffer {
  const positions = Float32Array.from([0, 0, 0, 1, 0, 0, 0, 1, 0]);
  const normals = Float32Array.from([0, 0, 1, 0, 0, 1, 0, 0, 1]);
  const uvs = Float32Array.from([0, 0, 1, 0, 0, 1]);
  const png = Buffer.from("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==", "base64");
  const parts = [positions, normals, uvs].map((a) => Buffer.from(a.buffer)).concat(png);
  let at = 0;
  const bufferViews = parts.map((b) => {
    const view = { buffer: 0, byteOffset: at, byteLength: b.length };
    at += b.length + ((4 - (b.length % 4)) % 4);
    return view;
  });
  const materials: Json[] = Array.from({ length: 5 + Math.floor(random() * 6) }, () => ({
    ...(chance(0.95) ? { name: pick(NAMES) } : {}),
    pbrMetallicRoughness: chance(0.7) ? { baseColorTexture: { index: 0 } } : { baseColorFactor: [1, 0, 0, 1] },
    ...(chance(0.15) ? { extensions: { KHR_materials_unlit: {} } } : {}),
    ...(chance(0.2) ? { extensions: { KHR_materials_clearcoat: { clearcoatFactor: 1 } } } : {}),
  }));
  const primitive = () => ({
    attributes: { POSITION: 0, NORMAL: 1, TEXCOORD_0: 2 },
    ...(chance(0.95) ? { material: Math.floor(random() * materials.length) } : {}),
  });
  const meshes: Json[] = [];
  const mesh = () => {
    meshes.push({ name: `M${meshes.length}`, primitives: Array.from({ length: chance(0.3) ? 2 : 1 }, primitive) });
    return meshes.length - 1;
  };
  const nodes: Json[] = [];
  const node = (name: string, more: Json = {}, children: number[] = []) => {
    nodes.push({ name, ...more, ...(children.length ? { children } : {}) });
    return nodes.length - 1;
  };
  const partNames = ["PART_wing", "PART wide", "PART_lamps"];
  const made = partNames.map((name) => {
    const child = node(`${name}_in`, { mesh: mesh() }, chance(0.5) ? [node("deep", { mesh: mesh() })] : []);
    return node(name, chance(0.5) ? { mesh: mesh() } : {}, [child]);
  });
  const body = node("BODY", { mesh: mesh() }, [node("doors", { mesh: mesh() }), node("STEER", { mesh: mesh() }), ...made]);
  const wheels = ["LF", "RF", "LR", "RR"].map((s) => node(`WHEEL_${s}`, { mesh: mesh() }));
  const extras: Json = {
    ...(variant % 3 === 0 ? {} : { wheelCentres: { WHEEL_LF: [1, 0, 1] } }),
    ...(variant % 7 === 6 ? {} : { skinMaps: Object.fromEntries(NAMES.filter(() => chance(0.7)).map((n) => [n, pick(["", ...FILES, ...FILES, "missing.png"])])) }),
    ...(variant % 5 === 4 ? {} : {
      partVariants: Object.fromEntries([...partNames.map((n) => n.replace(" ", "_")), "PART_none"].filter(() => chance(0.8))
        .map((n) => [n, ["base", "wide", "night"].filter(() => chance(0.5))])),
    }),
  };
  // Extras on another node too: only the car's own count, and the first with wheel centres is the car
  const other = node("other", chance(0.5)
    ? { extras: { skinMaps: { black: "paint.png", trim: "paint.png" }, ...(chance(0.5) ? { wheelCentres: { WHEEL_LF: [1, 0, 1] } } : {}) } }
    : {});
  const car = node(variant % 3 === 1 ? "SOMETHING" : "CAR", { extras }, [other, body, ...wheels]);
  const binary = Buffer.concat(parts.map((b) => Buffer.concat([b, Buffer.alloc((4 - (b.length % 4)) % 4)])));
  const json = {
    asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: [car] }], nodes, meshes, materials, bufferViews,
    accessors: [["VEC3", 0], ["VEC3", 1], ["VEC2", 2]].map(([type, bufferView]) =>
      ({ bufferView, componentType: 5126, count: 3, type, min: type === "VEC3" ? [0, 0, 0] : [0, 0], max: type === "VEC3" ? [1, 1, 1] : [1, 1] })),
    images: [{ bufferView: 3, mimeType: "image/png" }], textures: [{ source: 0 }],
    extensionsUsed: ["KHR_materials_unlit", "KHR_materials_clearcoat"],
    buffers: [{ byteLength: binary.length }],
  };
  let text = Buffer.from(JSON.stringify(json));
  text = Buffer.concat([text, Buffer.alloc((4 - (text.length % 4)) % 4, 0x20)]);
  const words = (...values: number[]) => {
    const out = Buffer.alloc(values.length * 4);
    values.forEach((v, i) => out.writeUInt32LE(v, i * 4));
    return out;
  };
  return Buffer.concat([words(0x46546c67, 2, 28 + text.length + binary.length), words(text.length, 0x4e4f534a), text,
    words(binary.length, 0x004e4942), binary]);
}

const rig = source("src/lib/ported-car-model.ts");
/** The rig's own lines: which parts a livery's variant shows, and `applySkin` */
const dress = new Function("extras", "bodyGroup", "find", "skinSlots", "skin", "loadSkinTexture", js(`
  const disposed = false;
  const proceduralLivery = null;
  ${cutBetween(rig, "  const parts: { node: THREE.Object3D; variants", "  // The body it wears:")}
  ${cutBetween(rig, "    for (const [name, variants] of Object.entries(extras.partVariants ?? {})) {", "    // Attach bodyGroup to chassisGroup BEFORE")}
  return applySkin();
`)) as (...args: unknown[]) => Promise<void>;

type Skin = { baseUrl: string; files?: string[]; variant?: string } | null;

async function modelAnswers(file: Buffer, skins: Skin[]): Promise<Json[]> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // Node has no pictures
  loader.register(() => ({ name: "reference", loadTexture: () => Promise.resolve(new THREE.Texture()) }) as never);
  const out: Json[] = [];
  for (const skin of skins) {
    const gltf = await loader.parseAsync(file.buffer.slice(file.byteOffset, file.byteOffset + file.byteLength) as ArrayBuffer, "");
    const model = gltf.scene as THREE.Object3D;
    const extras = (portedCarRoot(model).userData ?? {}) as { skinMaps?: Record<string, string> };
    // Before the slots' copies take the materials' places
    const numbers = new Map<THREE.Object3D, number>();
    const nodeOf = (o: THREE.Object3D): number => gltf.parser.associations.get(o as never)?.nodes ?? (o.parent ? nodeOf(o.parent) : -1);
    model.traverse((o) => {
      const mesh = o as THREE.Mesh;
      if (mesh.isMesh) numbers.set(o, gltf.parser.associations.get(mesh.material as never)?.materials ?? -1);
    });
    const slots = extras.skinMaps ? collectSkinSlots([model], extras.skinMaps) : [];
    await dress(extras, model, (name: string) => model.getObjectByName(name), slots, skin, (url: string) =>
      Promise.resolve(url.endsWith("missing.png") ? null : Object.assign(new THREE.Texture(), { file: url })));
    const coats: Record<string, string> = {};
    const hidden = new Set<number>();
    const slotted = new Set<number>();
    model.traverse((o) => {
      const mesh = o as THREE.Mesh;
      if (!mesh.isMesh) return;
      const material = mesh.material as THREE.MeshStandardMaterial;
      const file = (material.map as unknown as { file?: string } | null)?.file;
      if (file) coats[numbers.get(o)!] = file;
      if (slots.some((s) => s.mat === material)) slotted.add(numbers.get(o)!);
      for (let up: THREE.Object3D | null = o; up; up = up.parent) if (!up.visible) hidden.add(nodeOf(o));
    });
    out.push({ skin, slots: [...slotted].sort((a, b) => a - b), coats, hidden: [...hidden].sort((a, b) => a - b) });
  }
  return out;
}

// --- The choices kept ---

const keptSource = source("src/lib/cars/car-skins.ts");
const load = new Function("parseModContentId", "localStorage", js(`
  ${cutBetween(keptSource, "const STORAGE_KEY", "let current:")}
  return load();
`)) as (...args: unknown[]) => Record<string, string>;

function keptChoices(): Json[] {
  const ids: unknown[] = ["lc26", "mod:a.b/c", "mod:author.pack0/skin_0_1", "x".repeat(60), "x".repeat(61), "", "a b", "é", "mod:a/b", "mod:a.b/",
    "mod:a.b/C", "mod:a.b/c/d", "mod:A.b/c", "mod:a.b.c/d", "mod:a.b", "a.b/c", "MOD:a.b/c", `mod:a.b/${"x".repeat(16)}`, `mod:a.b/${"x".repeat(17)}`,
    `mod:${"a".repeat(16)}.${"b".repeat(24)}/c`, `mod:${"a".repeat(17)}.b/c`, "a-b_C9", "a.b", "mod:a.b/_c", "mod:a.b/c\n", 3, null, true, {}, ["lc26"]];
  const out: Json[] = [];
  for (let i = 0; i < 400; i++) {
    const saved: unknown = chance(0.05)
      ? pick<unknown>([[], null, "x", 3, ["lc26", "a"]])
      : Object.fromEntries(Array.from({ length: Math.floor(random() * 6) }, () => [String(pick(ids.slice(0, 25))), pick(ids)]));
    out.push({ saved, taken: load(parseModContentId, { getItem: () => JSON.stringify(saved) }) });
  }
  return out;
}

async function main(): Promise<void> {
  const own = process.env.MODEL;
  const folder = "/skins/worn";
  if (own) {
    const files = [undefined, ["body.jpg"], []];
    process.stdout.write(JSON.stringify({ packages: [], kept: [], cars: [{ file: own,
      answers: await modelAnswers(readFileSync(own), [null, ...files.map((f) => ({ baseUrl: folder, files: f }))]) }] }));
    return;
  }
  const cars: Json[] = [];
  for (let variant = 0; variant < 60; variant++) {
    const glb = madeUpCar(variant);
    const skins: Skin[] = [null, { baseUrl: folder }];
    for (let i = 0; i < 4; i++)
      skins.push({ baseUrl: folder, ...(chance(0.7) ? { files: FILES.filter(() => chance(0.6)) } : {}),
        ...(chance(0.7) ? { variant: pick(["base", "wide", "night", "other"]) } : {}) });
    cars.push({ glb: glb.toString("base64"), answers: await modelAnswers(glb, skins) });
  }
  process.stdout.write(`${JSON.stringify({ packages: choices(packages()), cars, kept: keptChoices() })}\n`);
}
void main();
