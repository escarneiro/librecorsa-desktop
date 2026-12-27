/**
 * Cars' materials as the web makes them ready, for tests/car_finish_test.cpp: cleanPortedCarMaterial
 * (ported-car-materials.ts) and liftCabinTrim (cabin-albedo-floor.ts) run on made-up cars, with what each surface takes
 * (car-surface.ts), and how a car gathers dirt and water (updateCarSurface).
 *
 * The cars are written here as GLB files: names that the rules look at, joined at random, the converter's extras,
 * pictures that are fillers, nearly black or bright. The rules read pictures through a canvas, which Node doesn't have:
 * the one here makes a smaller copy as native/content/car_finish.cpp does, so that all else can be compared to the last
 * bit; what Chromium's own makes of it is compared by eye on real cars.
 *
 * From the repository's root:
 *   npx tsx native/tools/car-finish-reference.ts > native/tests/car_finish_reference.json
 * MODELS=a.glb:b.glb for cars of one's own instead, read with LCD_FINISH_REFERENCE=
 */
import { readFileSync } from "node:fs";
import sharp from "sharp";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { liftCabinTrim } from "../../src/lib/render/cabin-albedo-floor";
import { carSurfaceKind, resetCarSurface, setCarSurfaceRain, updateCarSurface, carSurfaceValuesOf } from "../../src/lib/render/car-surface";
import { CABIN_TRIM_KEY, cleanPortedCarMaterial } from "../../src/lib/render/ported-car-materials";
import { PROBE_ENV_GAIN_KEY } from "../../src/lib/render/probe-env-gain";

const CASES = 200;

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
const random = mulberry32(20261225);
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const count = (lo: number, hi: number) => lo + Math.floor(random() * (hi - lo + 1));
const pick = <T>(from: readonly T[]): T => from[Math.floor(random() * from.length)];

interface Picture {
  width: number;
  height: number;
  rgba: Uint8Array;
}

/** As `shrunk` in car_finish.cpp */
function shrunk(image: Picture, width: number, height: number): Uint8ClampedArray {
  const shares = (i: number, to: number, from: number) => {
    const scale = from / to;
    const begin = i * scale;
    const end = begin + scale;
    const all: { at: number; weight: number }[] = [];
    for (let at = Math.floor(begin); at < from && at < end; at++) {
      const weight = Math.min(end, at + 1) - Math.max(begin, at);
      if (weight > 1e-9) all.push({ at, weight });
    }
    return all;
  };
  const out = new Uint8ClampedArray(width * height * 4);
  for (let y = 0; y < height; y++)
    for (let x = 0; x < width; x++) {
      const sum = [0, 0, 0, 0];
      let whole = 0;
      for (const row of shares(y, height, image.height))
        for (const column of shares(x, width, image.width)) {
          const at = (row.at * image.width + column.at) * 4;
          const weight = row.weight * column.weight;
          for (let c = 0; c < 3; c++) sum[c] += weight * image.rgba[at + 3] * image.rgba[at + c];
          sum[3] += weight * image.rgba[at + 3];
          whole += weight;
        }
      const at = (y * width + x) * 4;
      for (let c = 0; c < 3 && sum[3] > 0; c++) out[at + c] = Math.floor(sum[c] / sum[3] + 0.5);
      out[at + 3] = Math.floor(sum[3] / whole + 0.5);
    }
  return out;
}

(globalThis as unknown as { document: unknown }).document = {
  createElement: () => {
    const canvas = {
      width: 0,
      height: 0,
      getContext: () => {
        let drawn: Uint8ClampedArray;
        return {
          drawImage: (image: Picture, _x: number, _y: number, w: number, h: number) => (drawn = shrunk(image, w, h)),
          getImageData: () => ({ data: drawn }),
        };
      },
    };
    return canvas;
  },
};

const NAMES = [
  "paint", "Carpaint", "car_body", "WCCARBODY", "livery", "Skin_01", "INT_Paint", "body_in", "interior", "Cockpit", "seat", "SEAT_belt", "cinture",
  "tyre", "Tire_FL", "tread", "Sidewall", "rubber_seal", "carbon", "Carbon_Weave", "carb", "wing_cf", "cf_wing", "cockpit_cf", "mirror", "MIRROR_face",
  "WorldGridMaterial", "chrome", "metal", "Rim", "alu", "ext_alu", "aluminium", "brake_disc", "caliper", "exhaust", "titanium", "brushed", "steel_bolt",
  "steelwheel", "glass", "GLASS_IN", "INT_GLASS2", "windscreen", "Window_Sticker", "Window_Sticker", "sticker window", "window", "Windshield", "glss", "side_glass", "windsc_l_in", "int_windows", "Black_Glass", "canopy",
  "visor", "light_glass", "ClearLED", "led", "sled", "LCD", "lens", "decal", "Number", "logo", "colour", "Color_2", "banner", "seat_cloth", "seatcloth",
  "fabric_008", "alcantara", "suede", "harness", "dashboard", "Dash", "carpet", "part_003", "part_009", "null", "Mat_null", "plastic", "Material.001",
  "shadow", "driver", "DRV_suit", "glove", "helmet", "suit", "indicator", "reverse", "motec", "gauge", "", "_in", "main_in", "tint_x", "int_plastic",
  "redbull", "display", "symbol",
];
const KN5: unknown[] = [
  undefined, undefined, undefined, ["EXT_CARPAINT"], ["ksPerPixel"], ["INT_dash"], ["interior_leather", "ksPerPixelMultiMap"], ["Dashboard"], ["Dashboard", "LCD"],
  ["GLASS_IN"], ["GLASS_IN", "glass"], ["sticker"], [], "paint", ["ext_carpaint_mm", 3], [3], ["fabric"], ["seat"], ["null"], ["int_seat", "null"],
];
const FINISHES: unknown[] = [
  undefined, undefined, undefined, undefined, {}, { ksAmbient: 1 }, { ksAmbient: 0.55 }, { ksAmbient: 0.52 }, { ksAmbient: 0.8 }, { ksAmbient: "1" }, { ksAmbient: 9 }, [], null, 1, "x",
];

const picture = (width: number, height: number, at: (x: number, y: number) => number[]): Picture => {
  const rgba = new Uint8Array(width * height * 4);
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) rgba.set(at(x, y), (y * width + x) * 4);
  return { width, height, rgba };
};

function makePicture(): Picture {
  const width = pick([1, 8, 13, 32, 40, chance(0.1) ? 150 : 20]);
  const height = pick([1, 8, 13, 32, 40, chance(0.1) ? 150 : 20]);
  const whole = () => Math.floor(random() * 256);
  const kind = random();
  if (kind < 0.12) return picture(width, height, () => [255, 255, 255, 255]);
  if (kind < 0.2) return picture(width, height, () => [255, 241, whole(), 255]);
  if (kind < 0.28) return picture(width, height, () => [255, whole(), 250, 255]);
  // Filler but for a corner
  if (kind < 0.33) return picture(width, height, (x, y) => (x < width / 8 && y < height / 8 ? [0, 0, 0, 255] : [255, 255, 255, 255]));
  if (kind < 0.37) return picture(40, 40, (x, y) => (x + y === 0 ? [0, 0, 0, 255] : [255, 255, 255, 255]));
  // An atlas, most of it empty
  if (kind < 0.42) return picture(150, 40, (x) => (x < 15 ? [count(1, 30), count(1, 30), count(1, 30), 255] : [0, 0, 0, 255]));
  const dark = count(1, 40);
  const bright = random() * 0.15;
  const holes = chance(0.3) ? 0.3 : 0;
  if (kind < 0.85)
    return picture(width, height, () => (chance(holes) ? [whole(), 90, 90, count(0, 60)] : chance(bright) ? [whole(), whole(), whole(), 255] : [count(0, dark), count(0, dark), count(0, dark), 255]));
  return picture(width, height, () => [whole(), whole(), whole(), 255]);
}

async function makeModel(): Promise<Buffer> {
  const chunks: Buffer[] = [];
  let length = 0;
  const bufferViews: unknown[] = [];
  const accessors: unknown[] = [];
  const view = (bytes: Buffer) => {
    const pad = (4 - (length % 4)) % 4;
    chunks.push(Buffer.alloc(pad), bytes);
    bufferViews.push({ buffer: 0, byteOffset: length + pad, byteLength: bytes.length });
    length += pad + bytes.length;
    return bufferViews.length - 1;
  };
  const accessor = (data: Float32Array | Uint32Array, type: string, per: number, extra = {}) =>
    accessors.push({ bufferView: view(Buffer.from(data.buffer)), componentType: data instanceof Uint32Array ? 5125 : 5126, count: data.length / per, type, ...extra }) - 1;

  const images: unknown[] = [];
  for (let i = count(2, 5); i > 0; i--) {
    const p = makePicture();
    images.push({ bufferView: view(await sharp(p.rgba, { raw: { width: p.width, height: p.height, channels: 4 } }).png().toBuffer()), mimeType: "image/png" });
  }
  const texture = () => ({ index: Math.floor(random() * images.length) });
  const placed = () => (chance(0.5) ? texture() : { ...texture(), extensions: { KHR_texture_transform: pick([{ scale: [40, 40] }, { offset: [0.25, -3], scale: [2, 7.5], rotation: 0.7 }, { rotation: -2 }]) } });
  const materials: unknown[] = [];
  const meshes: unknown[] = [];
  const nodes: unknown[] = [];
  const dim = () => pick([0, 0.005, 0.02, 0.12, 0.3, 0.43, 0.45, 0.8, 1]);
  for (let i = count(4, 10); i > 0; i--) {
    const pbr: Record<string, unknown> = {};
    if (chance(0.7)) pbr.metallicFactor = pick([0, 0.4, 0.99, 1]);
    if (chance(0.7)) pbr.roughnessFactor = pick([0, 0.1, 0.2, 0.5, 0.7, 1]);
    if (chance(0.3)) pbr.metallicRoughnessTexture = placed();
    if (chance(0.65)) pbr.baseColorTexture = texture();
    const grey = dim();
    if (chance(0.7)) pbr.baseColorFactor = [...(chance(0.6) ? [grey, grey, grey] : [dim(), dim(), dim()]), pick([1, 1, 0.84, 0.5, 0.1])];
    const material: Record<string, unknown> = { pbrMetallicRoughness: pbr };
    const name = chance(0.7) ? pick(NAMES) : `${pick(NAMES)}${pick(["", "_", " ", ".", "-", "2"])}${pick(NAMES)}`;
    if (name) material.name = name;
    if (chance(/glass|window|windsc|canopy|pane/i.test(name) ? 0.8 : 0.25)) material.alphaMode = "BLEND";
    else if (chance(0.15)) material.alphaMode = "MASK";
    if (chance(0.1)) material.emissiveFactor = pick([[1, 1, 1], [0, 0.0001, 0], [0, 0, 0.0002]]);
    if (chance(0.08)) material.emissiveTexture = texture();
    const kn5 = pick(KN5);
    const acFinish = pick(FINISHES);
    const extras = { ...(kn5 !== undefined ? { kn5 } : {}), ...(acFinish !== undefined ? { acFinish } : {}) };
    if (Object.keys(extras).length || chance(0.1)) material.extras = extras;
    const extensions: Record<string, unknown> = {};
    if (chance(0.2)) extensions.KHR_materials_clearcoat = { clearcoatFactor: pick([0, 0.5, 1]), clearcoatRoughnessFactor: pick([0, 0.4]), ...(chance(0.4) ? { clearcoatTexture: placed() } : {}) };
    if (chance(0.3)) extensions.KHR_materials_specular = { specularFactor: pick([0.2, 1]), specularColorFactor: pick([[1, 1, 1], [0.5, 2, 1]]), ...(chance(0.4) ? { specularTexture: placed() } : {}) };
    if (chance(0.03)) extensions.KHR_materials_unlit = {};
    if (Object.keys(extensions).length) material.extensions = extensions;
    materials.push(material);

    // Triangles over a part of the picture: slivers, across its edge, more than once over it
    const triangles = count(1, 6);
    const uvs = new Float32Array(triangles * 6);
    const spread = pick([0.01, 0.3, 0.9, 2]);
    for (let t = 0; t < triangles; t++) {
      const at = [between(-2, 2), between(-2, 2)];
      for (let k = 0; k < 6; k++) uvs[t * 6 + k] = at[k % 2] + random() * spread;
    }
    const places = new Float32Array(triangles * 9).map(() => between(-1, 1));
    const attributes: Record<string, number> = {
      POSITION: accessor(places, "VEC3", 3, { min: [-1, -1, -1], max: [1, 1, 1] }),
      NORMAL: accessor(new Float32Array(triangles * 9).fill(1), "VEC3", 3),
    };
    if (chance(0.93)) attributes.TEXCOORD_0 = accessor(uvs, "VEC2", 2);
    meshes.push({ name: `mesh${meshes.length}`, primitives: [{ attributes, indices: accessor(Uint32Array.from({ length: triangles * 3 }, (_, k) => k), "SCALAR", 1), material: materials.length - 1 }] });
    nodes.push({ name: `part${nodes.length}`, mesh: meshes.length - 1 });
  }
  const json = {
    asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: nodes.map((_, i) => i) }], nodes, meshes, materials, accessors, bufferViews, images,
    textures: images.map((_, source) => ({ source })), buffers: [{ byteLength: length }],
    extensionsUsed: ["KHR_materials_clearcoat", "KHR_materials_specular", "KHR_materials_unlit", "KHR_texture_transform"],
  };
  const pad = (b: Buffer, by: number) => Buffer.concat([b, Buffer.alloc((4 - (b.length % 4)) % 4, by)]);
  const text = pad(Buffer.from(JSON.stringify(json)), 0x20);
  const bytes = pad(Buffer.concat(chunks), 0);
  const header = Buffer.alloc(20);
  header.write("glTF");
  header.writeUInt32LE(2, 4);
  header.writeUInt32LE(28 + text.length + bytes.length, 8);
  header.writeUInt32LE(text.length, 12);
  header.write("JSON", 16);
  const second = Buffer.alloc(8);
  second.writeUInt32LE(bytes.length, 0);
  second.write("BIN\0", 4);
  return Buffer.concat([header, text, second, bytes]);
}

/** Each material of the file as it ends up; null for one that no part has */
async function finished(glb: Buffer): Promise<unknown[]> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  const jsonLength = glb.readUInt32LE(12);
  const json = JSON.parse(glb.subarray(20, 20 + jsonLength).toString());
  const start = 28 + jsonLength;
  const pictures = await Promise.all(
    (json.images ?? []).map(async (image: { bufferView: number }) => {
      const v = json.bufferViews[image.bufferView];
      const from = start + (v.byteOffset ?? 0);
      const { data, info } = await sharp(glb.subarray(from, from + v.byteLength)).ensureAlpha().raw().toBuffer({ resolveWithObject: true });
      return { width: info.width, height: info.height, rgba: new Uint8Array(data) };
    })
  );
  loader.register(() => ({
    name: "reference",
    loadTexture: (index: number) => Promise.resolve(Object.assign(new THREE.Texture(pictures[json.textures[index].source] as never), { flipY: false })),
  }) as never);
  const gltf = await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "");
  const out: unknown[] = json.materials.map(() => null);
  const results: { index: number; material: THREE.Material }[] = [];
  gltf.scene.traverse((o) => {
    const mesh = o as THREE.Mesh;
    if (!mesh.isMesh) return;
    const index = gltf.parser.associations.get(mesh.material as THREE.Material)?.materials;
    mesh.material = cleanPortedCarMaterial(mesh.material as THREE.Material);
    if (index !== undefined) results.push({ index, material: mesh.material });
  });
  const lifted = liftCabinTrim(gltf.scene, (m) => m.userData[CABIN_TRIM_KEY] === true);
  // Which picture it is, and the rows that place it
  const where = (t: THREE.Texture | null) => {
    if (!t) return null;
    t.updateMatrix();
    const e = t.matrix.elements;
    return [pictures.indexOf(t.image as never), e[0], e[3], e[6], e[1], e[4], e[7]];
  };
  for (const { index, material } of results) {
    const p = material as THREE.MeshPhysicalMaterial;
    if (!p.isMeshStandardMaterial) continue;
    const physical = p.isMeshPhysicalMaterial === true;
    out[index] = {
      name: p.name,
      colour: [p.color.r, p.color.g, p.color.b, p.opacity],
      metalness: p.metalness,
      roughness: p.roughness,
      metalMap: !!p.metalnessMap,
      roughMap: !!p.roughnessMap,
      metalRoughAt: where(p.metalnessMap ?? p.roughnessMap),
      specularAt: where(physical ? p.specularIntensityMap : null),
      clearcoatAt: where(physical ? p.clearcoatMap : null),
      physical,
      clearcoat: physical ? p.clearcoat : 0,
      clearcoatRoughness: physical ? p.clearcoatRoughness : 0,
      specular: physical ? [p.specularColor.r, p.specularColor.g, p.specularColor.b, p.specularIntensity] : [1, 1, 1, 1],
      nap: physical && p.sheen > 0 ? [p.sheenColor.r, p.sheenColor.g, p.sheenColor.b] : null,
      brushed: p.userData.lcAniso === true,
      reflection: p.userData[PROBE_ENV_GAIN_KEY] ?? 1,
      flake: p.userData.lcPaint?.flake ?? 0,
      peel: p.userData.lcPaint?.peel ?? 0,
      surface: carSurfaceKind(p) ?? "",
      trim: p.userData[CABIN_TRIM_KEY] === true,
      lift: lifted.get(p) ?? 1,
    };
  }
  return out;
}

/** Drives on and off the road, some in rain, as `updateCarSurface` follows them */
function grime() {
  return Array.from({ length: 30 }, () => {
    const root = new THREE.Object3D();
    resetCarSurface(root);
    let tyres = [0, 0, 0, 0];
    let speedMs = between(0, 70);
    let rain = 0;
    let mud = 0;
    return Array.from({ length: 80 }, () => {
      if (chance(0.15)) tyres = tyres.map(() => pick([0, 0.2, 0.3, random(), 1, 1.4]));
      if (chance(0.2)) speedMs = pick([0, between(0, 80), between(60, 100)]);
      if (chance(0.05)) rain = pick([0, 0, 0.01, 0.02, random(), 1]);
      if (chance(0.05)) mud = pick([0, random(), 1]);
      const seconds = chance(0.05) ? between(0.2, 3) : between(0, 0.05);
      setCarSurfaceRain(rain);
      updateCarSurface(root, { tyreDirt: tyres, speedMs, mud }, seconds, 0);
      const now = carSurfaceValuesOf(root);
      return { tyres, speedMs, rain, mud, seconds, dirt: now?.grime.x ?? null, wet: now?.grime.z ?? null };
    });
  });
}

void (async () => {
  const own = process.env.MODELS?.split(":").filter(Boolean);
  const models: unknown[] = [];
  if (own) for (const file of own) models.push({ file, materials: await finished(readFileSync(file)) });
  else
    for (let i = 0; i < CASES; i++) {
      const glb = await makeModel();
      models.push({ glb: glb.toString("base64"), materials: await finished(glb) });
    }
  process.stdout.write(JSON.stringify({ models, ...(own ? {} : { grime: grime() }) }) + "\n");
})();
