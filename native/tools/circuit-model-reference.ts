/**
 * Made-up circuit models, made ready as the web's scene builder makes them, for tests/circuit_model_test.cpp. The
 * traverse of `loadTrack` (scene-builder.ts) is cut out of the file and run here as it is, with the real
 * cleanScanMaterial, cutSceneryBoxes, isCutMaterialMesh, DECAL_NODES and withRoughDiffuse; and the road's and the
 * ground's detail (applyAsphaltSheen, applySurfaceDetail, applyGroundDetail), and what rain does; the calls for water do
 * nothing.
 *
 * The models are written here, byte by byte, with what the rules look at: names given twice, with spaces and dots,
 * extras of every kind on nodes, meshes and materials, meshes shared by nodes, parts without a material, turned and
 * mirrored nodes, two scenes. Their pictures are all soft (alpha in steps from 0 to 1): in Node the web can't read a
 * picture and takes every one as soft, which the port works out from the pixels. alpha-kind-reference.ts checks that
 * reading against Chromium.
 *
 * From the repository's root:
 *   npx tsx native/tools/circuit-model-reference.ts > native/tests/circuit_model_reference.json
 */
import { readFileSync } from "node:fs";
import { transformSync } from "esbuild";
import sharp from "sharp";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { registerCutout, setAlphaToCoverage } from "../../src/lib/render/alpha-coverage";
import { applyAsphaltSheen, type RacingLineMask } from "../../src/lib/render/asphalt-sheen";
import { cleanScanMaterial, SPARSE_CUTOUT } from "../../src/lib/render/scan-materials";
import { inheritedTag } from "../../src/lib/render/fit-visual-road";
import { applyTracksideWetness, type TracksideWetKind } from "../../src/lib/render/trackside-wet";
import { applySurfaceDetail, surfaceKindForName, type SurfaceKind } from "../../src/lib/render/surface-detail";
import { castShadowExtra, SHADOW_RECEIVE_ONLY, shouldMeshCastShadow } from "../../src/lib/scene-builder";
import { applyWireAa } from "../../src/lib/render/wire-aa";
import { cutSceneryBoxes, isCutMaterialMesh } from "../../src/lib/scenery-cuts";

const CASES = 120;
/** Then models whose materials all meet the cleaning's rarer branches: see-through, stored kinds, concrete, unlit */
const FOCUSED = 40;
let focused = false;
/** Then circuits that say what was done to them when they were built, on nodes, on what is in them and on their meshes */
const TAGGED = 60;
let tagged = false;
/**
 * Then circuits for what throws a shadow: scenery of every name, low and tall, laid on the ground, shaped, decals, the
 * `castShadow` extra, and the circuit's own lists of what throws none. Their chances are drawn apart, so that the
 * cases before them stay as they were
 */
const SHADOWED = 80;
let shadowed = false;
/**
 * Then circuits of cut-outs: leaves, fences, nets and wire by their materials' names and by their objects', from both
 * sides and from one, some of them paint
 */
const CUT_OUT = 80;
let cutOut = false;
const CUT_OUT_NAMES = ["trees", "trees", "Leaves", "", "crowd", "wire", "FENCE_a", "net", "Net_2", "a.net", "nets", "planet", "Magnet", "2net3", "chian", "Chain", "mesh01", "Grate", "bird_cage", "catch", "concrete", "old concrete"];
const CUT_OUT_NODES = ["", "a", "Safety_Fence", "wire.1", "nets", "net 2", "Kenneth", "mesh", "grate", "Cage", "catch", "NET", "chain"];
const CUT_OUT_EXTRAS: unknown[] = [undefined, undefined, undefined, undefined, undefined, { depthOffset: -1 }, { depthOffset: "2" }, { depthOffset: "2" }, { depthOffset: null }, { decal: true }, { decal: 0 }, { alphaKind: "cutout" }, { alphaKind: "cutout" }, { alphaKind: "opaque" }];
/**
 * Then circuits of ground: roads by their materials' names and by their nodes', kerbs, gravel, grass, concrete, and
 * photos of the whole site with a closer picture in their emissive texture
 */
const GROUND = 100;
let ground = false;
const GROUND_NAMES = [
  "asphalt", "asph_01", "ROAD", "road", "tarmac-old", "apsh", "pitlane", "Pit_Lane", "parking", "service_road", "kerb", "Curb_red", "cord", "runoff", "RUN_OFF",
  "rumble", "sausage", "gravel", "sand", "laterite", "hoggin", "pebbles", "shingle", "grass", "GRAS", "lawn", "verge", "turf", "Infield", "meadow", "concrete",
  "Pit_Apron", "paving", "pavement", "cement", "pitwall", "pit_wall", "", "terrain", "grass_shadow", "kerb light", "Sandwich_Sign", "asphalt_decal", "roof_concrete",
  "sea", "grass tent", "house sand", "window", "gravel_glaze", "display", "Led_cord", "river sand", "skyline grass", "garage_asph", "tower", "logo_run_off", "advert turf", "facade", "cloud", "banner", "screen", "lamp", "lake", "water", "building", "collider",
  "trees_grass", "fence_grass", "wire_asph", "concrete", "kerb_sand", "sand_grass", "grass_concrete", "concrete_asph",
];
const GROUND_TOPS = ["Track_Model", "Track_Model", "Track_Model", "Track_Model", "Track_Asphalt_Road", "Track_Kerbs", "Track_Markings", "Terrain", "Scenery", "Track_Runoff_Paint"];
const GROUND_EXTRAS: unknown[] = [
  undefined, ...Array(12).fill({ groundDetail: { tileM: 4, mean: [0.2, 0.3, 0.1] } }),
  { groundDetail: { tileM: 4, mean: [0.2, 0.3, 0.1] } }, { groundDetail: { tileM: 2.5, mean: [0.01, 0.5, 0.25] } }, { groundDetail: { tileM: 0, mean: [1, 1, 1] } },
  { groundDetail: { tileM: "3", mean: [1, 1, 1] } }, { groundDetail: { tileM: 3, mean: [1, 1] } }, { groundDetail: { tileM: 3 } }, { groundDetail: { mean: [1, 1, 1] } },
  { groundDetail: true }, { groundDetail: null }, { groundDetail: { tileM: -1, mean: [1, 1, 1] } }, { groundDetail: { tileM: 7, mean: [0.4, 0.3, 0.2] }, depthOffset: -1 },
  { groundDetail: { tileM: 7, mean: [0.4, 0.3, 0.2] }, alphaKind: "cutout" }, { groundDetail: { tileM: 3, mean: [1, 1, 1, 1] } },
];
/** Then circuits of cables: tubes a few centimetres across, long and short, by their materials' names, some of them see-through */
const CABLED = 60;
let cabled = false;
const CABLE_NAMES = ["stahlseil", "Cable_1", "WIRE", "cbl", "rope", "barbed_wire", "wire_asph", "cable concrete", "wire", "steel"];
const SHADOW_TOPS = ["Track_Model", "Track_Model", "Track_Model", "Prop_Tree", "Env_Hill", "Track_Fence", "Track_Kerbs", "Terrain", "Lake", "Scenery", "prop_low", "Track_Pit_Markings", "Track_Runoff_Paint"];
const SHADOW_NAMES = ["", "a", "wall", "wall", "post.1", "post.1", "Prop_x"];
const SHADOW_EXTRAS: unknown[] = [
  undefined, undefined, undefined, undefined, undefined, { castShadow: true }, { castShadow: false }, { castShadow: 1 }, { castShadow: null },
  { onGround: true }, { onGround: 1 }, { keepShape: true }, { keepShape: 0 }, { keepShape: false }, { decal: true }, { decal: 0 },
  { name: "wall" }, { name: "" }, { name: false }, { name: 7 }, { materialName: "grass" },
];
const CUT_TAGS: unknown[] = [true, true, false, null, 0, "", undefined, undefined].map((sceneryCut) => ({ sceneryCut }));
const BAKED_TAGS: unknown[] = [{ roadFitted: true, seamsFilled: true }, { roadFitted: true, seamsFilled: true }, { roadFitted: true }, {}, { seamsFilled: 1 }];

const sceneBuilder = readFileSync("src/lib/scene-builder.ts", "utf8");

/** The text between two markers, which must each be there once */
function cutBetween(source: string, from: string, to: string): string {
  const start = source.indexOf(from);
  const end = source.indexOf(to, start + from.length);
  if (start < 0 || end < 0 || source.indexOf(from, start + 1) >= 0) throw new Error(`can't find "${from}" … "${to}" once`);
  return source.slice(start, end);
}

/** A top-level declaration, up to the `;` or the closing brace at its own depth */
function cutDeclaration(source: string, head: string): string {
  const start = source.indexOf(head);
  if (start < 0 || source.indexOf(head, start + 1) >= 0) throw new Error(`"${head}" isn't in scene-builder.ts once`);
  let depth = 0;
  for (let i = start; i < source.length; i++) {
    const c = source[i];
    if ("([{".includes(c)) depth++;
    else if (")]}".includes(c)) {
      depth--;
      if (depth === 0 && c === "}" && head.startsWith("function")) return source.slice(start, i + 1);
    } else if (c === ";" && depth === 0) return source.slice(start, i + 1);
  }
  throw new Error(`"${head}" has no end`);
}

const ts = (code: string) => transformSync(code, { loader: "ts" }).code;

// The loop over the circuit's objects, as a function of the names it uses
const loop = cutBetween(sceneBuilder, "const nodes: THREE.Object3D[] = [];\n      root.traverse(", "\n      return sceneryLoad.then(");
const isTrackModelsBaked = new Function(`${ts(cutDeclaration(sceneBuilder, "function isTrackModelsBaked"))}\nreturn isTrackModelsBaked;`)() as (
  root: THREE.Object3D,
  flag: string
) => boolean;
const THIN_NODE = new Function(`${ts(cutDeclaration(sceneBuilder, "const THIN_NODE"))}\nreturn THIN_NODE;`)() as RegExp;
const helpers = [
  cutDeclaration(sceneBuilder, "const DECAL_NODES"),
  cutDeclaration(sceneBuilder, "const ROUGH_DIFFUSE"),
  cutDeclaration(sceneBuilder, "const roughDiffuseConversions"),
  cutDeclaration(sceneBuilder, "function withRoughDiffuse"),
].join("\n");
const STUBS = [
  "showColliders", "colliderDebugMaterial", "SHADOW_RECEIVE_ONLY", "castShadowExtra", "shouldMeshCastShadow",
  "sceneryKind", "prepareTreeGeometry", "singlePassTransparency", "registerCutout", "SPARSE_CUTOUT", "THIN_NODE",
  "applySceneryDetail", "applyAsphaltSheen", "sheenMask", "applyTracksideWetness", "surfaceKindForName",
  "applySurfaceDetail", "tieredAnisotropy", "applyWireAa", "isCircuitWater", "registerCircuitWater",
  "noShadowMeshNames", "noShadowMaterialNames", "roadMaterialNames", "TRACK_SETUP_SLICE_MS", "yieldCpuSlice", "current",
  "disposeTree", "SupersededLoad",
];
const AsyncFunction = (async () => {}).constructor as FunctionConstructor;
const prepare = new AsyncFunction(
  "THREE", "root", "cutMaterialNames", "cutBoxes", "cleanScanMaterial", "cutSceneryBoxes", "isCutMaterialMesh", "inheritedTag", ...STUBS,
  ts(`${helpers}\nconst decalClones = new WeakMap();\nconst box = new THREE.Box3();\nconst size = new THREE.Vector3();\nasync function run() {\n${loop}\n}`) + "\nawait run();"
) as (...args: unknown[]) => Promise<void>;
/** What a material was given, but for the grass that a photo of the ground gets by itself */
const surfaces = new WeakMap<THREE.Material, SurfaceKind>();
/** What rain does to each */
const wets = new WeakMap<THREE.Material, TracksideWetKind>();
/** The radius of each cable */
const cables = new WeakMap<THREE.Material, number>();
const stubs: Record<string, unknown> = {
  showColliders: false,
  colliderDebugMaterial: () => null,
  SHADOW_RECEIVE_ONLY,
  castShadowExtra,
  shouldMeshCastShadow,
  sceneryKind: () => null,
  prepareTreeGeometry: () => false,
  singlePassTransparency: () => {},
  registerCutout: (mat: THREE.Material, thin: boolean) => {
    // With several samples to a pixel, as on High. That lowers the material's own cut at once: put back, or a copy made
    // of it later would have it lowered twice
    const own = mat.alphaTest;
    registerCutout(mat, thin);
    mat.alphaTest = own;
  },
  SPARSE_CUTOUT,
  THIN_NODE,
  applySceneryDetail: () => {},
  applyAsphaltSheen,
  sheenMask: { texture: new THREE.Texture(), worldMin: new THREE.Vector2(), worldSize: new THREE.Vector2(1, 1) } satisfies RacingLineMask,
  applyTracksideWetness: (mat: THREE.Material, scan: boolean) => {
    const kind = applyTracksideWetness(mat, scan);
    if (kind) wets.set(mat, kind);
  },
  surfaceKindForName,
  applySurfaceDetail: (mat: THREE.Material, kind: SurfaceKind) => {
    if (applySurfaceDetail(mat, kind)) surfaces.set(mat, kind);
  },
  tieredAnisotropy: () => {},
  applyWireAa: (mesh: THREE.Mesh) => {
    const radius = applyWireAa(mesh);
    if (radius !== null) cables.set(mesh.material as THREE.Material, radius);
  },
  isCircuitWater: () => false,
  registerCircuitWater: () => {},
  roadMaterialNames: new Set(),
  TRACK_SETUP_SLICE_MS: Infinity,
  yieldCpuSlice: () => Promise.resolve(),
  current: () => true,
  disposeTree: () => {},
  SupersededLoad: Error,
};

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

let random = mulberry32(20261221);
const pick = <T>(list: readonly T[]): T => list[Math.floor(random() * list.length)];
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const count = (lo: number, hi: number) => lo + Math.floor(random() * (hi - lo + 1));

const TOP_NAMES = [
  "Track_Model", "Track_Model", "Track_Model", "Track_Markings", "Track_Pit_Markings", "Track_Runoff_Decals",
  "Track_Kerbs", "Track_Kerbs_Visual", "Track_Kerb_Blocks", "Track_Runoff_Paint", "Track_Collider_Road",
  "Track_Surface_Kerb", "Groove_1", "Scenery", "Track Model", "Track.Model", "Track_Model ", "", "Track\u00a0Model",
  "Track_Kerbs[0]", "Track_Markings\u3000", "Track\tModel", "Track_Model.", "Track_Kerbs\nVisual",
];
const CHILD_NAMES = ["", "a", "Track_Model", "Track_Markings", "part", "node b", "Track_Kerbs_Visual"];
const MESH_NAMES = ["", "", "m", "Track_Kerbs_Visual", "Track_Model", "Track_Markings", "Track_Kerbs"];
const SCENE_NAMES = ["", "", "Scene", "Track_Model", "Track_Markings"];
const NODE_EXTRAS: unknown[] = [
  undefined, undefined, undefined, { collider: "road" }, { collider: "" }, { collider: 0 }, { collider: 1 },
  { hidden: true }, { hidden: false }, { hidden: "no" }, { hidden: null }, { decal: true }, { decal: 0 },
  { decal: "yes" }, { decal: true, collider: false }, { collider: false }, { decal: false }, "text", 5, [1], null,
  { surface: "road", grip: 1, hidden: true }, { decal: [] }, { collider: {} },
  { sceneryCut: true }, { sceneryCut: true }, { sceneryCut: false }, { sceneryCut: 0 }, { sceneryCut: "" }, { sceneryCut: null },
  { roadFitted: true }, { seamsFilled: true }, { roadFitted: true, seamsFilled: true }, { roadFitted: 1 },
];
const MATERIAL_NAMES = [
  "", "metal_rail", "Armco", "asphalt", "GRASS_01", "kerb", "steel_road", "concrete", "Concrete_Wall", "trees", "fence",
  "glass", "Paint", "pole", "TRUSS", "sand", "Truss_concrete", "cord", "apsh-shader", "concrete", "old concrete",
];
const MATERIAL_EXTRAS: unknown[] = [
  undefined, undefined, undefined, { alphaKind: "opaque" }, { alphaKind: "cutout" }, { alphaKind: "soft" },
  { alphaKind: "bogus" }, { depthOffset: -1 }, { depthOffset: -3.5 }, { depthOffset: "2" }, { depthOffset: 0 },
  { alphaKind: "cutout", depthOffset: -2 }, { decal: true }, "x", null, { alphaKind: "opaque" }, { alphaKind: "cutout" },
];

/** A soft picture: alpha in steps over every pixel */
async function softPng(): Promise<Buffer> {
  const width = 8;
  const height = 8;
  const raw = Buffer.alloc(width * height * 4);
  for (let i = 0; i < width * height; i++) raw.set([200, 120 + i, 40, i * 4], i * 4);
  return sharp(raw, { raw: { width, height, channels: 4 } }).png().toBuffer();
}

interface Built {
  glb: Buffer;
  cutMaterials: string[];
  cutBoxes: number[][];
  noShadowMeshes: string[];
  noShadowMaterials: string[];
  roadMaterials: string[];
}

/** One made-up circuit model, written as a GLB */
function makeModel(png: Buffer): Built {
  const json: Record<string, unknown[] | unknown> = { asset: { version: "2.0" } };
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

  const image = view(png);
  json.images = [{ bufferView: image, mimeType: "image/png" }];
  json.textures = [{ source: 0 }];

  const materials: Record<string, unknown>[] = [];
  for (let i = count(2, 8); i > 0; i--) {
    const pbr: Record<string, unknown> = {};
    const metal = pick([undefined, 0, 0.3, 0.8, 1]);
    if (metal !== undefined) pbr.metallicFactor = metal;
    const rough = pick([undefined, 0.1, 0.5, 0.7, 0.9, 1]);
    if (rough !== undefined) pbr.roughnessFactor = rough;
    if (chance(focused ? 0.1 : 0.25)) pbr.metallicRoughnessTexture = { index: 0 };
    if (focused || chance(0.55)) pbr.baseColorTexture = { index: 0 };
    const alpha = focused ? pick([1, 0.99]) : pick([1, 1, 0.995, 0.99, 0.99, 0.989, 0.5]);
    if (alpha !== 1 || chance(0.3)) pbr.baseColorFactor = [1, 0.8, 0.6, alpha];
    const material: Record<string, unknown> = { pbrMetallicRoughness: pbr };
    if (ground) {
      if (chance(0.8)) material.emissiveTexture = { index: 0 };
      if (chance(0.2)) material.emissiveFactor = [0.1, 0, 0.2];
    }
    const name = cabled ? pick(CABLE_NAMES) : ground ? pick(GROUND_NAMES) : cutOut ? pick(CUT_OUT_NAMES) : focused ? pick(["concrete", "Concrete_Wall", "trees", ""]) : pick(MATERIAL_NAMES);
    if (name) material.name = name;
    const mode = cabled ? pick([undefined, "OPAQUE", "MASK", "BLEND"]) : cutOut ? pick(["MASK", "MASK", "MASK", "BLEND"]) : focused ? "BLEND" : pick([undefined, "OPAQUE", "MASK", "BLEND", "BLEND", "BLEND"]);
    if (mode) material.alphaMode = mode;
    if (chance(focused ? 0.6 : 0.35)) material.alphaCutoff = pick([0.1, 0.5, 0.7]);
    if (cutOut && chance(0.1)) material.alphaCutoff = 0;
    if (chance(cutOut ? 0.75 : 0.3)) material.doubleSided = true;
    const extras = ground ? pick(GROUND_EXTRAS) : cutOut ? pick(CUT_OUT_EXTRAS) : focused
      ? pick([{ alphaKind: "opaque" }, { alphaKind: "cutout" }, { alphaKind: "cutout", depthOffset: "2" }, { depthOffset: true }, { depthOffset: null }, { depthOffset: [1] }, { alphaKind: "opaque", depthOffset: -1 }])
      : pick(MATERIAL_EXTRAS);
    if (extras !== undefined) material.extras = extras;
    if (chance(focused ? 0.3 : 0.15)) material.extensions = { KHR_materials_clearcoat: { clearcoatFactor: 0.5 } };
    else if (chance(focused ? 0.3 : 0.1)) material.extensions = { KHR_materials_unlit: {} };
    materials.push(material);
  }
  json.materials = materials;
  json.extensionsUsed = ["KHR_materials_clearcoat", "KHR_materials_unlit"];

  const meshes: Record<string, unknown>[] = [];
  for (let i = count(1, 5); i > 0; i--) {
    const primitives: Record<string, unknown>[] = [];
    for (let p = chance(0.6) ? 1 : count(2, 3); p > 0; p--) {
      const vertices = count(3, 12);
      const thick = cabled ? pick([0.002, 0.03, 0.05, 0.08]) : 0;
      const tall = cabled ? pick([0.2, 0.45, 1, 5]) : 0;
      const position: number[] = [];
      const normal: number[] = [];
      const uv: number[] = [];
      for (let v = 0; v < vertices; v++) {
        if (cabled) position.push(between(0, thick), (v % 2) * tall + between(0, thick), between(0, thick));
        else position.push(between(-20, 20), shadowed ? between(-0.62, 0.62) : between(-20, 20), between(-20, 20));
        normal.push(0, 1, 0);
        uv.push(random(), random());
      }
      const triangles: number[] = [];
      for (let t = count(1, 12) * 3; t > 0; t--) triangles.push(Math.floor(random() * vertices));
      const primitive: Record<string, unknown> = {
        attributes: { POSITION: floats(position, "VEC3", true), NORMAL: floats(normal, "VEC3"), TEXCOORD_0: floats(uv, "VEC2") },
        indices: indices(triangles),
      };
      if (!chance(0.15)) primitive.material = Math.floor(random() * materials.length);
      primitives.push(primitive);
    }
    const mesh: Record<string, unknown> = { primitives };
    const name = tagged ? "Track_Model" : shadowed ? pick(SHADOW_NAMES) : cutOut ? pick(CUT_OUT_NODES) : pick(MESH_NAMES);
    if (name) mesh.name = name;
    if (tagged) mesh.extras = pick(CUT_TAGS);
    else if (shadowed) mesh.extras = pick(SHADOW_EXTRAS);
    else if (chance(0.25)) mesh.extras = pick(NODE_EXTRAS.filter((e) => e !== undefined));
    meshes.push(mesh);
  }
  json.meshes = meshes;

  const nodes: Record<string, unknown>[] = [];
  const makeNode = (name: string, depth: number): number => {
    const node: Record<string, unknown> = {};
    nodes.push(node);
    const index = nodes.length - 1;
    if (name) node.name = name;
    if (chance(0.75)) node.mesh = Math.floor(random() * meshes.length);
    const extras = tagged ? { ...(pick(CUT_TAGS) as object), ...(pick(BAKED_TAGS) as object) } : focused ? pick([undefined, undefined, { decal: true }]) : pick(NODE_EXTRAS);
    if (extras !== undefined) node.extras = extras;
    if (shadowed) {
      delete node.extras;
      const own = pick(SHADOW_EXTRAS);
      if (own !== undefined) node.extras = own;
    }
    // Often what a circuit prepared when it was built says
    if (!tagged && !shadowed && name === "Track_Model" && chance(0.4)) node.extras = pick([{ roadFitted: true, seamsFilled: true, sceneryCut: true }, { roadFitted: true }, { seamsFilled: true, roadFitted: "yes" }, { sceneryCut: true }]);
    if (chance(0.5)) node.translation = [between(-30, 30), between(-5, 5), between(-30, 30)];
    if (chance(shadowed ? 0.15 : 0.4)) {
      const q = new THREE.Quaternion(between(-1, 1), between(-1, 1), between(-1, 1), between(-1, 1)).normalize();
      node.rotation = [q.x, q.y, q.z, q.w];
    }
    if (chance(0.25)) node.scale = [pick([1, 2, 0.5, -1]), pick([1, 1.5]), pick([1, -1, 3])];
    if (depth < 3 && chance(0.55)) {
      const children: number[] = [];
      for (let c = count(1, 3); c > 0; c--) children.push(makeNode(tagged ? pick(["", "a"]) : shadowed ? pick(SHADOW_NAMES) : cutOut ? pick(CUT_OUT_NODES) : pick(CHILD_NAMES), depth + 1));
      node.children = children;
    }
    return index;
  };
  const scenes: Record<string, unknown>[] = [];
  for (let s = chance(0.85) ? 1 : 2; s > 0; s--) {
    const roots: number[] = [];
    for (let r = count(1, 5); r > 0; r--) roots.push(makeNode(cabled ? pick(["Track_Model", "Track_Model", "Scenery", "Track_Kerbs", "Track_Markings"]) : ground ? pick(GROUND_TOPS) : shadowed ? pick(SHADOW_TOPS) : tagged ? pick(["Track_Model", ""]) : (focused || cutOut) && chance(0.7) ? "Track_Model" : pick(TOP_NAMES), 0));
    const scene: Record<string, unknown> = { nodes: roots };
    const name = pick(SCENE_NAMES);
    if (name) scene.name = name;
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
  const glb = Buffer.concat([header, chunk(0x4e4f534a, text), chunk(0x004e4942, bin)]);

  const names = materials.map((m) => (m.name as string | undefined) ?? "");
  const cutMaterials = chance(0.5) ? [] : [...new Set(Array.from({ length: count(1, 3) }, () => pick([...names, ""])))];
  const cutBoxes = !tagged && chance(0.4)
    ? []
    : Array.from({ length: count(1, 3) }, () => {
        const c = [between(-35, 35), between(-10, 10), between(-35, 35)];
        const h = [between(2, 25), between(2, 25), between(2, 25)];
        return [c[0] - h[0], c[1] - h[1], c[2] - h[2], c[0] + h[0], c[1] + h[1], c[2] + h[2]];
      });
  const noShadowMeshes = shadowed && chance(0.4) ? Array.from({ length: count(1, 2) }, () => pick(["wall", "post.1", "post1", "wall_1", "a", "7"])) : [];
  const noShadowMaterials = shadowed && chance(0.4) ? Array.from({ length: count(1, 2) }, () => pick([...names.filter((n) => n), "grass"])) : [];
  const roadMaterials = ground ? Array.from({ length: count(0, 3) }, () => pick([...names, "ROAD", ""])) : [];
  return { glb, cutMaterials, cutBoxes, noShadowMeshes, noShadowMaterials, roadMaterials };
}

interface PartOut {
  /** Its triangles' corners as drawn: none when it isn't */
  triangles: number[];
  material?: Record<string, number | boolean | string>;
  casts?: boolean;
}

function materialOut(object: THREE.Mesh): Record<string, number | boolean | string> {
  const m = object.material as THREE.MeshStandardMaterial;
  const patches = m.customProgramCacheKey();
  const closer = patches.includes("ground-detail");
  return {
    metalness: m.metalness ?? -1,
    roughness: m.roughness ?? -1,
    blend: m.transparent,
    alphaTest: m.alphaTest,
    depthWrite: m.depthWrite,
    depthBias: m.polygonOffset ? -m.polygonOffsetFactor : 0,
    order: object.renderOrder,
    leaf: m.customProgramCacheKey().includes("scenery-leaf"),
    coverage: m.alphaToCoverage,
    cable: cables.get(m) ?? 0,
    wet: patches.includes("trackside-wet") ? wets.get(m)! : "",
    sparse: m.customProgramCacheKey().includes("fence-far"),
    ...(ground || patches.includes("surface-detail") ? { surface: patches.includes("surface-detail") ? (surfaces.get(m) ?? "grass") : "" } : {}),
    ...(ground
      ? { road: patches.includes("asphalt-sheen"), closer: closer ? (m.userData.groundDetail as { tileM: number }).tileM : 0, glows: Boolean(m.emissiveMap) }
      : {}),
  };
}

async function run(built: Built): Promise<{ roadFitted: boolean; seamsFilled: boolean; nodes: (PartOut[] | null)[] }> {
  const loader = new GLTFLoader();
  loader.register(() => ({
    name: "reference",
    loadTexture: (index: number) => Promise.resolve(Object.assign(new THREE.Texture(), { userData: { index } })),
  }) as never);
  const ab = built.glb.buffer.slice(built.glb.byteOffset, built.glb.byteOffset + built.glb.byteLength) as ArrayBuffer;
  const gltf = await loader.parseAsync(ab, "");
  const root = gltf.scene;
  root.name = "CircuitTrack";
  root.updateMatrixWorld(true);
  const baked = { roadFitted: isTrackModelsBaked(root, "roadFitted"), seamsFilled: isTrackModelsBaked(root, "seamsFilled") };
  await prepare(
    THREE, root, new Set(built.cutMaterials), built.cutBoxes, cleanScanMaterial, cutSceneryBoxes, isCutMaterialMesh, inheritedTag,
    ...STUBS.map((name) => (name === "noShadowMeshNames" ? new Set(built.noShadowMeshes) : name === "noShadowMaterialNames" ? new Set(built.noShadowMaterials) : name === "roadMaterialNames" ? new Set(built.roadMaterials) : stubs[name]))
  );

  // The glTF nodes beside Three.js's objects: a node of several parts is a group of them, its own children after
  const json = gltf.parser.json as { nodes: { mesh?: number; children?: number[] }[]; meshes: { primitives: unknown[] }[]; scenes: { nodes?: number[] }[]; scene?: number };
  const out: (PartOut[] | null)[] = json.nodes.map(() => null);
  const walk = (index: number, object: THREE.Object3D, drawn: boolean) => {
    const def = json.nodes[index];
    const shown = drawn && object.visible;
    const parts = def.mesh === undefined ? 0 : json.meshes[def.mesh].primitives.length;
    const partObjects = parts === 1 ? [object] : object.children.slice(0, parts);
    if (parts > 0)
      out[index] = partObjects.map((p) => {
        const mesh = p as THREE.Mesh;
        const visible = shown && (p === object || p.visible);
        if (!visible) return { triangles: [] };
        const triangles = Array.from(mesh.geometry.index!.array);
        return triangles.length ? { triangles, material: materialOut(mesh), casts: mesh.castShadow } : { triangles };
      });
    const children = def.children ?? [];
    const childObjects = object.children.slice(parts === 1 ? 0 : parts);
    if (childObjects.length !== children.length) throw new Error("the objects aren't the nodes");
    children.forEach((child, i) => walk(child, childObjects[i], shown));
  };
  const roots = json.scenes[json.scene ?? 0].nodes ?? [];
  if (root.children.length !== roots.length) throw new Error("the scene's objects aren't its nodes");
  roots.forEach((r, i) => walk(r, root.children[i], true));
  return { ...baked, nodes: out };
}

async function main(): Promise<void> {
  setAlphaToCoverage(true);
  const png = await softPng();
  const cases = [];
  for (let c = 0; c < CASES + FOCUSED + TAGGED + SHADOWED + CUT_OUT + GROUND + CABLED; c++) {
    focused = c >= CASES && c < CASES + FOCUSED;
    tagged = c >= CASES + FOCUSED && c < CASES + FOCUSED + TAGGED;
    shadowed = c >= CASES + FOCUSED + TAGGED && c < CASES + FOCUSED + TAGGED + SHADOWED;
    cabled = c >= CASES + FOCUSED + TAGGED + SHADOWED + CUT_OUT + GROUND;
    ground = !cabled && c >= CASES + FOCUSED + TAGGED + SHADOWED + CUT_OUT;
    cutOut = !ground && !cabled && c >= CASES + FOCUSED + TAGGED + SHADOWED;
    if (c === CASES + FOCUSED + TAGGED) random = mulberry32(20261224);
    if (cutOut && c === CASES + FOCUSED + TAGGED + SHADOWED) random = mulberry32(20261225);
    if (c === CASES + FOCUSED + TAGGED + SHADOWED + CUT_OUT) random = mulberry32(20261226);
    if (c === CASES + FOCUSED + TAGGED + SHADOWED + CUT_OUT + GROUND) random = mulberry32(20261227);
    const built = makeModel(png);
    const result = await run(built);
    cases.push({ glb: built.glb.toString("base64"), cutMaterials: built.cutMaterials, cutBoxes: built.cutBoxes, ...(shadowed ? { noShadowMeshes: built.noShadowMeshes, noShadowMaterials: built.noShadowMaterials } : {}), ...(ground ? { roadMaterials: built.roadMaterials } : {}), ...result });
  }
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/circuit-model-reference.ts", cases })}\n`);
}

const warn = console.warn;
console.warn = (...args: unknown[]) => {
  // Extras that aren't an object, which the models have on purpose
  if (typeof args[0] === "string" && args[0].includes("Ignoring primitive type .extras")) return;
  warn(...args);
};
void main();
